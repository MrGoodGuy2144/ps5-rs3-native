// SPDX-License-Identifier: GPL-3.0-or-later
#include "files_cache.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include "disk.h"
#include "files_internal.h"

#define BLOCK 65536
enum { MOST = 4096, RUN = 16 };
#define LIMIT ((size_t)256 << 20) /* more than this waiting: whoever writes helps to write out */
struct block { int64_t since; uint8_t dirty; char data[BLOCK]; }; /* always the whole block of the file */
struct file {
  struct file* next;
  uint64_t dev, ino;
  pthread_mutex_t lock;
  struct block** b;
  size_t room, held;   /* entries of b; blocks in memory */
  int64_t size;
  int refs, out, in;   /* descriptors of the program; our own two, -1 = none: then nothing is cached */
};
static struct { struct file* f; int64_t pos; int flags; } g_fd[MOST];
static struct file* g_files;
/* Order: g_going, g_list, a file's lock. */
static pthread_mutex_t g_going = PTHREAD_MUTEX_INITIALIZER; /* held while blocks are written out */
static pthread_mutex_t g_list = PTHREAD_MUTEX_INITIALIZER;
static size_t g_waiting; /* bytes of all blocks in memory */
static int64_t g_now;

static struct file* of(int fd) { return (unsigned)fd < MOST ? __atomic_load_n(&g_fd[fd].f, __ATOMIC_ACQUIRE) : NULL; }
int cache_has(int fd) { return of(fd) != NULL; }

int cache_opened(int fd, const char* path, int flags, int truncate) {
  struct stat st;
  if ((unsigned)fd >= MOST || fstat(fd, &st) || !S_ISREG(st.st_mode)) return truncate ? ftruncate(fd, 0) : 0;
  disk_opened(fd);
  pthread_mutex_lock(&g_list);
  struct file* f = g_files;
  while (f && (f->dev != (uint64_t)st.st_dev || f->ino != (uint64_t)st.st_ino)) f = f->next;
  if (!f && (f = ps5_calloc(1, sizeof *f))) {
    f->dev = (uint64_t)st.st_dev;
    f->ino = (uint64_t)st.st_ino;
    f->size = st.st_size;
    f->out = f->in = -1;
    pthread_mutex_init(&f->lock, NULL);
    f->next = g_files;
    g_files = f;
  }
  if (f) {
    pthread_mutex_lock(&f->lock);
    if (!f->refs++ && !f->held) f->size = st.st_size; /* somebody else may have changed it meanwhile */
    if (f->out < 0 && (flags & O_ACCMODE) != O_RDONLY && !(flags & (O_FSYNC | O_DIRECT))) {
      f->out = open(path, O_WRONLY | O_CLOEXEC, 0);
      f->in = f->out < 0 ? -1 : open(path, O_RDONLY | O_CLOEXEC, 0);
      if (f->in < 0 && f->out >= 0) { close(f->out); f->out = -1; }
      if (f->out >= 0) { disk_opened(f->out); disk_opened(f->in); }
    }
    pthread_mutex_unlock(&f->lock);
    g_fd[fd].pos = 0;
    g_fd[fd].flags = flags;
    __atomic_store_n(&g_fd[fd].f, f, __ATOMIC_RELEASE);
  }
  pthread_mutex_unlock(&g_list);
  return !truncate ? 0 : f ? cache_truncate(fd, 0) : ftruncate(fd, 0);
}
void cache_closed(int fd) {
  struct file* f = of(fd);
  disk_closed(fd);
  if (!f) return;
  __atomic_store_n(&g_fd[fd].f, NULL, __ATOMIC_RELEASE);
  pthread_mutex_lock(&g_list);
  --f->refs; /* cache_step() frees it */
  pthread_mutex_unlock(&g_list);
}

void cache_dup2(int fd, int to) {
  struct file* f = of(fd);
  cache_closed(to);
  if (!f) return;
  pthread_mutex_lock(&g_list);
  ++f->refs;
  pthread_mutex_unlock(&g_list);
  g_fd[to].pos = g_fd[fd].pos;
  g_fd[to].flags = g_fd[fd].flags;
  disk_opened(to);
  __atomic_store_n(&g_fd[to].f, f, __ATOMIC_RELEASE);
}

/* ---- the program's calls ---- */
static struct block* at(struct file* f, int64_t pos) { size_t i = (size_t)(pos / BLOCK); return i < f->room ? f->b[i] : NULL; }
static size_t part(int64_t pos, size_t n) { size_t left = BLOCK - (size_t)(pos % BLOCK); return n < left ? n : left; }
/* From the drive, zeros after its end. 0 or -1. */
static int load(int fd, int64_t pos, char* p, size_t n) {
  if (lseek(fd, pos, SEEK_SET) < 0) return -1;
  while (n) {
    int64_t r = disk_read(fd, p, n);
    if (r < 0) return -1;
    if (!r) { ps5_memset(p, 0, n); return 0; }
    p += r;
    n -= (size_t)r;
  }
  return 0;
}
int64_t cache_read(int fd, void* to, size_t n) {
  struct file* f = of(fd);
  char* p = to;
  size_t got = 0;
  if ((g_fd[fd].flags & O_ACCMODE) == O_WRONLY) { errno = EBADF; return -1; }
  pthread_mutex_lock(&f->lock);
  int64_t pos = g_fd[fd].pos;
  struct stat st;
  if (pos >= f->size && !f->held && !fstat(fd, &st)) f->size = st.st_size; /* grown from outside? */
  if (pos >= f->size) n = 0;
  else if (n > (uint64_t)(f->size - pos)) n = (size_t)(f->size - pos);
  while (got < n) {
    struct block* b = at(f, pos);
    size_t k = part(pos, n - got);
    if (b) ps5_memcpy(p + got, b->data + pos % BLOCK, k);
    else {
      while (k < n - got && !at(f, pos + (int64_t)k)) k += part(pos + (int64_t)k, n - got - k);
      if (load(fd, pos, p + got, k)) { int e = errno; pthread_mutex_unlock(&f->lock); errno = e; return -1; }
    }
    got += k;
    pos += (int64_t)k;
  }
  g_fd[fd].pos = pos;
  pthread_mutex_unlock(&f->lock);
  return (int64_t)got;
}
/* The block for a write of [pos, pos + n). NULL: no memory, or the rest of it cannot be read. */
static struct block* take(struct file* f, int64_t pos, size_t n) {
  size_t i = (size_t)(pos / BLOCK);
  if (i >= f->room) {
    size_t room = i + 1 + i / 2;
    struct block** b = ps5_realloc(f->b, room * sizeof *b);
    if (!b) return NULL;
    ps5_memset(b + f->room, 0, (room - f->room) * sizeof *b);
    f->b = b;
    f->room = room;
  }
  struct block* b = f->b[i];
  if (!b) {
    if (!(b = ps5_malloc(sizeof *b))) return NULL;
    b->dirty = 0;
    int64_t start = (int64_t)i * BLOCK;
    if (start >= f->size) ps5_memset(b->data, 0, BLOCK);
    else if ((pos > start || pos + (int64_t)n < (f->size < start + BLOCK ? f->size : start + BLOCK)) ) {
      if (load(f->in, start, b->data, BLOCK)) { ps5_free(b); return NULL; }
    } else ps5_memset(b->data, 0, BLOCK);
    f->b[i] = b;
    ++f->held;
    __atomic_add_fetch(&g_waiting, BLOCK, __ATOMIC_RELAXED);
  }
  if (!b->dirty) { b->dirty = 1; b->since = __atomic_load_n(&g_now, __ATOMIC_RELAXED); }
  return b;
}
int64_t cache_write(int fd, const void* from, size_t n) {
  struct file* f = of(fd);
  const char* p = from;
  size_t put = 0;
  int64_t r = 0;
  if ((g_fd[fd].flags & O_ACCMODE) == O_RDONLY) { errno = EBADF; return -1; }
  if (!n) return 0;
  if (__atomic_load_n(&g_waiting, __ATOMIC_RELAXED) > LIMIT) cache_step(__atomic_load_n(&g_now, __ATOMIC_RELAXED), 0);
  pthread_mutex_lock(&f->lock);
  int64_t pos = g_fd[fd].flags & O_APPEND ? f->size : g_fd[fd].pos;
  while (put < n) {
    size_t k = part(pos, n - put);
    struct block* b = f->out < 0 ? NULL : take(f, pos, k);
    if (b) ps5_memcpy(b->data + pos % BLOCK, p + put, k);
    else { /* directly; only where nothing is waiting, or the order would change */
      if (at(f, pos)) { errno = ENOMEM; r = -1; break; }
      if (f->out < 0) k = n - put;
      if (lseek(fd, pos, SEEK_SET) < 0 || (r = disk_write(fd, p + put, k)) < 0) { r = -1; break; }
      k = (size_t)r;
      if (!k) break;
    }
    put += k;
    pos += (int64_t)k;
    if (pos > f->size) f->size = pos;
  }
  int e = errno;
  g_fd[fd].pos = pos;
  pthread_mutex_unlock(&f->lock);
  errno = e;
  return put ? (int64_t)put : r;
}
int64_t cache_seek(int fd, int64_t off, int whence) {
  struct file* f = of(fd);
  pthread_mutex_lock(&f->lock);
  int64_t from = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? g_fd[fd].pos : whence == SEEK_END ? f->size : -1, to = -1;
  if (from < 0 || __builtin_add_overflow(from, off, &to) || to < 0) { errno = EINVAL; to = -1; }
  else g_fd[fd].pos = to;
  pthread_mutex_unlock(&f->lock);
  return to;
}
static void drop(struct file* f, size_t i) {
  ps5_free(f->b[i]);
  f->b[i] = NULL;
  --f->held;
  __atomic_sub_fetch(&g_waiting, BLOCK, __ATOMIC_RELAXED);
}
int cache_truncate(int fd, int64_t n) {
  struct file* f = of(fd);
  pthread_mutex_lock(&g_going); /* nothing may be on its way to the part that goes */
  pthread_mutex_lock(&f->lock);
  int r = ftruncate(fd, n), e = errno;
  if (!r) {
    for (size_t i = (size_t)((n + BLOCK - 1) / BLOCK); i < f->room && f->held; ++i) if (f->b[i]) drop(f, i);
    struct block* b = n % BLOCK ? at(f, n) : NULL;
    if (b) ps5_memset(b->data + n % BLOCK, 0, BLOCK - (size_t)(n % BLOCK));
    f->size = n;
  }
  pthread_mutex_unlock(&f->lock);
  pthread_mutex_unlock(&g_going);
  errno = e;
  return r;
}
int64_t cache_size(uint64_t dev, uint64_t ino, int64_t host_size) {
  pthread_mutex_lock(&g_list);
  struct file* f = g_files;
  while (f && (f->dev != dev || f->ino != ino)) f = f->next;
  if (f) {
    pthread_mutex_lock(&f->lock);
    if (f->held) host_size = f->size;
    pthread_mutex_unlock(&f->lock);
  }
  pthread_mutex_unlock(&g_list);
  return host_size;
}

/* ---- writing out, with g_going held ---- */
static char g_run[RUN * BLOCK];
/* 0: nothing (more) to do in this file; 1: some blocks written; -1: the drive refused them, they stay. */
static int write_run(struct file* f, int64_t now, int64_t age) {
  size_t i = 0, k = 0, n = 0;
  pthread_mutex_lock(&f->lock);
  if (f->held) while (i < f->room && !(f->b[i] && f->b[i]->dirty && now - f->b[i]->since >= age)) ++i;
  else i = f->room;
  int64_t start = (int64_t)i * BLOCK;
  for (; k < RUN && i + k < f->room && f->b[i + k] && f->b[i + k]->dirty; ++k) {
    struct block* b = f->b[i + k];
    ps5_memcpy(g_run + k * BLOCK, b->data, BLOCK);
    b->dirty = 0;
  }
  n = k * BLOCK;
  if (k && start + (int64_t)n > f->size) n = (size_t)(f->size - start);
  pthread_mutex_unlock(&f->lock);
  if (!k) return 0;
  int bad = lseek(f->out, start, SEEK_SET) < 0;
  for (size_t put = 0; put < n && !bad;) {
    int64_t r = disk_write(f->out, g_run + put, n - put);
    if (r > 0) put += (size_t)r; else bad = 1;
  }
  int e = errno;
  pthread_mutex_lock(&f->lock);
  for (size_t j = i; j < i + k; ++j) {
    if (bad && !f->b[j]->dirty) { f->b[j]->dirty = 1; f->b[j]->since = now; }
    else if (!f->b[j]->dirty) drop(f, j);
  }
  pthread_mutex_unlock(&f->lock);
  errno = e;
  return bad ? -1 : 1;
}
size_t cache_step(int64_t now, int64_t age) {
  __atomic_store_n(&g_now, now, __ATOMIC_RELAXED);
  pthread_mutex_lock(&g_going);
  pthread_mutex_lock(&g_list);
  struct file* f = g_files; /* new ones come in front, and only this function takes one away */
  pthread_mutex_unlock(&g_list);
  for (; f; f = f->next) {
    int r;
    while ((r = write_run(f, now, age)) > 0) {}
    if (r < 0) CORE_LOG_ONCE("a file could not be written (error %d); it is tried again", errno);
  }
  pthread_mutex_lock(&g_list);
  for (struct file** p = &g_files; (f = *p);) {
    if (f->refs || f->held) { p = &f->next; continue; }
    *p = f->next;
    if (f->out >= 0) { disk_closed(f->out); disk_closed(f->in); close(f->out); close(f->in); }
    pthread_mutex_destroy(&f->lock);
    ps5_free(f->b);
    ps5_free(f);
  }
  pthread_mutex_unlock(&g_list);
  pthread_mutex_unlock(&g_going);
  return __atomic_load_n(&g_waiting, __ATOMIC_RELAXED);
}
static int flush(struct file* f) {
  int r;
  pthread_mutex_lock(&g_going);
  while ((r = write_run(f, 0, INT64_MIN)) > 0) {}
  pthread_mutex_unlock(&g_going);
  return r;
}
int cache_sync(int fd) { return flush(of(fd)) ? -1 : disk_sync(fd); }
int cache_forget(int fd) {
  if (flush(of(fd)) || lseek(fd, g_fd[fd].pos, SEEK_SET) < 0) return -1;
  cache_closed(fd);
  return 0;
}
