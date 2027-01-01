// SPDX-License-Identifier: GPL-3.0-or-later
/* FILE with glibc's layout. The program reads _IO_read_ptr/_IO_read_end and the
 * EOF and error bits itself (inline getc), so those are the real state; the rest
 * is ours, behind the glibc part. One buffer, used for reading or for writing:
 *   reading:  the descriptor's position belongs to read_end
 *   writing:  write_base..write_ptr is waiting to be written */
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "files.h"
#include "files_cache.h"
#include "files_internal.h"

#define PUSH 64          /* room for ungetc() before the buffer */
#define BUFFER 16384
struct guest_file {
  struct linux_file f;
  pthread_mutex_t mutex;
  void* owner;           /* identifies the thread that holds the lock */
  int depth;
  uint8_t* buf;          /* PUSH bytes, then `size` bytes */
  size_t size;
  int mode;              /* LINUX_IOFBF, ..; -1 = not decided */
  uint8_t can_read, can_write, append, writing, pushed, fixed;
  struct guest_file *next, *prev;
  linux_mbstate rd;
  char* remove_path;     /* tmpfile that could not be unlinked while open */
};
static struct guest_file std[3] = {
  {.f = {.flags = (int)LINUX_IO_MAGIC, .fileno = 0}, .mode = -1, .can_read = 1, .fixed = 1, .next = &std[1]},
  {.f = {.flags = (int)LINUX_IO_MAGIC, .fileno = 1}, .mode = -1, .can_write = 1, .fixed = 1, .next = &std[2], .prev = &std[0]},
  {.f = {.flags = (int)LINUX_IO_MAGIC, .fileno = 2}, .mode = LINUX_IONBF, .can_write = 1, .fixed = 1, .prev = &std[1]}};
void *ps5_data_stdin = &std[0], *ps5_data_stdout = &std[1], *ps5_data_stderr = &std[2];
static struct guest_file* all = &std[0];
static pthread_mutex_t all_lock = PTHREAD_MUTEX_INITIALIZER;

/* ---- locking, recursive as flockfile() demands ---- */
static void lock(struct guest_file* g) {
  void* me = files_private();
  if (__atomic_load_n(&g->owner, __ATOMIC_RELAXED) == me) { ++g->depth; return; }
  pthread_mutex_lock(&g->mutex);
  __atomic_store_n(&g->owner, me, __ATOMIC_RELAXED);
  g->depth = 1;
}
static void unlock(struct guest_file* g) {
  if (--g->depth) return;
  __atomic_store_n(&g->owner, NULL, __ATOMIC_RELAXED);
  pthread_mutex_unlock(&g->mutex);
}
void ps5_flockfile(struct guest_file* g) { lock(g); }
void ps5_funlockfile(struct guest_file* g) { unlock(g); }

/* ---- buffer ---- */
static int ready(struct guest_file* g) { /* decides the mode and gets the memory */
  if (g->mode < 0) {
    struct linux_stat st;
    int saved = g_errno;
    g->mode = !ps5___fxstat64(1, g->f.fileno, &st) && (st.st_mode & 0170000) == 0020000 ? LINUX_IOLBF : LINUX_IOFBF; /* a terminal */
    g_errno = saved;
  }
  if (g->buf) return 0;
  if (!g->size) g->size = g->mode == LINUX_IONBF ? 1 : BUFFER;
  g->buf = ps5_malloc(PUSH + g->size);
  if (!g->buf) { g->f.flags |= LINUX_IO_ERR; return -1; }
  g->f.read_ptr = g->f.read_end = g->f.read_base = g->buf + PUSH;
  return 0;
}
static size_t unread(const struct guest_file* g) { return (size_t)(g->f.read_end - g->f.read_ptr); }
static void drop_read(struct guest_file* g) {
  if (g->buf) g->f.read_ptr = g->f.read_end = g->f.read_base = g->buf + PUSH;
  g->pushed = 0;
}
/* All of it, or -1 with the error bit. */
static int write_all(struct guest_file* g, const char* s, size_t n, size_t* done) {
  *done = 0;
  while (*done < n) {
    int64_t k = ps5_write(g->f.fileno, s + *done, n - *done);
    if (k < 0) { g->f.flags |= LINUX_IO_ERR; return -1; }
    *done += (size_t)k;
  }
  return 0;
}
static int flush(struct guest_file* g) {
  size_t n = (size_t)(g->f.write_ptr - g->f.write_base), done;
  if (!g->writing || !n) return 0;
  int r = write_all(g, g->f.write_base, n, &done);
  ps5_memmove(g->f.write_base, g->f.write_base + done, n - done); /* what failed stays for later */
  g->f.write_ptr -= done;
  return r;
}
static int to_read(struct guest_file* g) {
  if (!g->can_read) { g->f.flags |= LINUX_IO_ERR; g_errno = LINUX_EBADF; return -1; }
  if (ready(g)) return -1;
  if (g->writing) {
    if (flush(g)) return -1;
    g->writing = 0;
    g->f.write_base = g->f.write_ptr = g->f.write_end = NULL;
  }
  return 0;
}
static int to_write(struct guest_file* g) {
  if (g->writing) return 0;
  if (!g->can_write) { g->f.flags |= LINUX_IO_ERR; g_errno = LINUX_EBADF; return -1; }
  if (ready(g)) return -1;
  if (unread(g)) { /* go back to where the program is */
    int saved = g_errno;
    ps5_lseek64(g->f.fileno, -(int64_t)unread(g), SEEK_CUR);
    g_errno = saved;
  }
  drop_read(g);
  g->writing = 1;
  g->f.write_base = g->f.write_ptr = (char*)g->buf + PUSH;
  g->f.write_end = g->f.write_base + g->size;
  return 0;
}
/* A read may wait for a user who should see the question first. */
static void flush_terminal(struct guest_file* g) {
  if (g->mode == LINUX_IOFBF || std[1].mode != LINUX_IOLBF || g == &std[1]) return;
  lock(&std[1]);
  flush(&std[1]);
  unlock(&std[1]);
}
/* Reads into p; 0 at the end or on an error, with the bit set. */
static size_t get_bytes(struct guest_file* g, void* p, size_t n) {
  int64_t k = ps5_read(g->f.fileno, p, n);
  if (k <= 0) { g->f.flags |= k ? LINUX_IO_ERR : LINUX_IO_EOF; return 0; }
  return (size_t)k;
}
static int fill(struct guest_file* g) { /* 0 = there is something to read now */
  if (to_read(g)) return -1;
  if (unread(g)) return 0;
  if (g->f.flags & LINUX_IO_EOF) return -1; /* the end stays, like in glibc since 2.28 */
  flush_terminal(g);
  drop_read(g);
  size_t k = get_bytes(g, g->f.read_base, g->size);
  g->f.read_end = g->f.read_base + k;
  return k ? 0 : -1;
}
static int get(struct guest_file* g) { return unread(g) || !fill(g) ? *g->f.read_ptr++ : LINUX_EOF; }

/* ---- reading ---- */
int ps5_fgetc(struct guest_file* g) { lock(g); int c = get(g); unlock(g); return c; }
int ps5___uflow(struct guest_file* g) { return ps5_fgetc(g); }
int ps5_getc(struct guest_file* g) { return ps5_fgetc(g); }

static size_t read_some(struct guest_file* g, char* p, size_t n) {
  size_t done = 0;
  while (done < n) {
    size_t k = unread(g);
    if (k) {
      if (k > n - done) k = n - done;
      ps5_memcpy(p + done, g->f.read_ptr, k);
      g->f.read_ptr += k;
      done += k;
    } else if (n - done >= BUFFER && g->buf && !g->writing && g->can_read && !(g->f.flags & LINUX_IO_EOF)) { /* large: straight to the target */
      flush_terminal(g);
      drop_read(g);
      if (!(k = get_bytes(g, p + done, n - done))) break;
      done += k;
    } else if (fill(g)) break;
  }
  return done;
}
/* size * n, and the number of whole items in `done` bytes */
static size_t item_bytes(size_t size, size_t n) {
  size_t bytes;
  return __builtin_mul_overflow(size, n, &bytes) ? SIZE_MAX : bytes;
}
static size_t items(size_t done, size_t bytes, size_t size, size_t n) { return done == bytes ? n : done / size; }

size_t ps5_fread(void* restrict p, size_t size, size_t n, struct guest_file* restrict g) {
  size_t bytes = item_bytes(size, n);
  if (!bytes) return 0;
  lock(g);
  size_t done = read_some(g, p, bytes);
  unlock(g);
  return items(done, bytes, size, n);
}
size_t ps5___fread_chk(void* restrict p, size_t room, size_t size, size_t n, struct guest_file* restrict g) {
  if (item_bytes(size, n) > room) files_overflow("fread");
  return ps5_fread(p, size, n, g);
}
char* ps5_fgets(char* restrict s, int n, struct guest_file* restrict g) {
  if (n <= 0) return NULL;
  if (n == 1) { *s = 0; return s; }
  lock(g);
  size_t left = (size_t)n - 1;
  char* p = s;
  const int before = g->f.flags & LINUX_IO_ERR;
  g->f.flags &= ~LINUX_IO_ERR;
  while (left && (unread(g) || !fill(g))) {
    size_t k = unread(g) < left ? unread(g) : left;
    const uint8_t* e = ps5_memchr(g->f.read_ptr, '\n', k);
    if (e) k = (size_t)(e - g->f.read_ptr) + 1;
    ps5_memcpy(p, g->f.read_ptr, k);
    g->f.read_ptr += k;
    p += k;
    left -= k;
    if (e) break;
  }
  char* r = p == s || ((g->f.flags & LINUX_IO_ERR) && g_errno != LINUX_EAGAIN) ? NULL : s;
  if (r) *p = 0;
  g->f.flags |= before;
  unlock(g);
  return r;
}
static int unget(struct guest_file* g, const uint8_t* s, size_t n) {
  if (to_read(g) || (size_t)(g->f.read_ptr - g->buf) < n) return -1;
  uint8_t* to = g->f.read_ptr - n;
  if (to < g->f.read_base || ps5_memcmp(to, s, n)) g->pushed = 1; /* the buffer no longer shows the file */
  ps5_memcpy(to, s, n);
  g->f.read_ptr = to;
  g->f.flags &= ~LINUX_IO_EOF;
  return 0;
}
int ps5_ungetc(int c, struct guest_file* g) {
  if (c == LINUX_EOF) return c;
  uint8_t b = (uint8_t)c;
  lock(g);
  int r = unget(g, &b, 1);
  unlock(g);
  return r ? LINUX_EOF : b;
}

/* ---- writing ---- */
/* On an error the error bit is set; the result is the number of bytes taken. */
static size_t put_bytes(struct guest_file* g, const char* s, size_t n) {
  size_t done, taken = 0;
  if (to_write(g)) return 0;
  if (g->mode == LINUX_IONBF) { write_all(g, s, n, &done); return done; }
  size_t now = 0; /* line mode: everything up to the last newline has to go out */
  if (g->mode == LINUX_IOLBF) for (now = n; now && s[now - 1] != '\n'; --now) {}
  while (taken < n) {
    size_t room = (size_t)(g->f.write_end - g->f.write_ptr), k = n - taken;
    if (g->f.write_ptr == g->f.write_base && k >= g->size) { /* large: directly */
      k -= k % g->size;
      if (write_all(g, s + taken, k, &done)) return taken + done;
      taken += k;
      continue;
    }
    if (!room) { if (flush(g)) return taken; continue; }
    if (k > room) k = room;
    ps5_memcpy(g->f.write_ptr, s + taken, k);
    g->f.write_ptr += k;
    taken += k;
    if (now && taken >= now) { /* the part after the newline waits */
      size_t keep = taken - now;
      char* end = g->f.write_ptr;
      now = 0;
      if (keep >= (size_t)(end - g->f.write_base)) continue; /* the newline went out directly */
      g->f.write_ptr = end - keep;
      int r = flush(g);
      ps5_memmove(g->f.write_ptr, end - keep, keep);
      g->f.write_ptr += keep;
      if (r) return 0;
    }
  }
  return taken;
}
void files_file_put(struct guest_file* g, const char* s, size_t n) { if (n) put_bytes(g, s, n); }
int files_file_vprintf(void* file, const char* fmt, va_list ap) {
  struct guest_file* g = file;
  int r;
  lock(g);
  const int before = g->f.flags & LINUX_IO_ERR;
  if (to_write(g)) { unlock(g); return -1; }
  g->f.flags &= ~LINUX_IO_ERR;
  if (g->mode == LINUX_IONBF) { /* in one piece, not in crumbs */
    char small[1024], *text = small;
    va_list ap2;
    va_copy(ap2, ap);
    r = ps5_vsnprintf(small, sizeof small, fmt, ap2);
    va_end(ap2);
    if (r >= (int)sizeof small) {
      text = ps5_malloc((size_t)r + 1);
      r = text ? ps5_vsnprintf(text, (size_t)r + 1, fmt, ap) : -1;
    }
    if (r > 0) put_bytes(g, text, (size_t)r);
    if (text != small) ps5_free(text);
  } else {
    struct sink o = {g, NULL, 0};
    r = files_vformat(&o, fmt, ap);
  }
  if (g->f.flags & LINUX_IO_ERR) r = -1;
  g->f.flags |= before;
  unlock(g);
  return r;
}
size_t ps5_fwrite(const void* restrict p, size_t size, size_t n, struct guest_file* restrict g) {
  size_t bytes = item_bytes(size, n);
  if (!bytes) return 0;
  lock(g);
  size_t done = put_bytes(g, p, bytes);
  unlock(g);
  return items(done, bytes, size, n);
}
int ps5_fputs(const char* restrict s, struct guest_file* restrict g) {
  size_t n = ps5_strlen(s);
  lock(g);
  int r = to_write(g) || put_bytes(g, s, n) != n ? LINUX_EOF : 1;
  unlock(g);
  return r;
}
int ps5_fputc(int c, struct guest_file* g) {
  char b = (char)c;
  lock(g);
  int r = put_bytes(g, &b, 1) == 1 ? (uint8_t)b : LINUX_EOF;
  unlock(g);
  return r;
}
int ps5_putc(int c, struct guest_file* g) { return ps5_fputc(c, g); }
void ps5_perror(const char* s) {
  char tmp[64];
  const char* text = files_strerror(g_errno);
  if (!text) { ps5_snprintf(tmp, sizeof tmp, "Unknown error %d", g_errno); text = tmp; }
  ps5___fprintf_chk(&std[2], 1, s && *s ? "%s: %s\n" : "%s%s\n", s ? s : "", text);
}

/* ---- wide characters, converted in the current locale ---- */
uint32_t ps5_fgetwc(struct guest_file* g) {
  int32_t wc;
  uint32_t r = LINUX_WEOF;
  lock(g);
  for (;;) {
    int c = get(g);
    if (c == LINUX_EOF) {
      if (g->rd.count && !(g->f.flags & LINUX_IO_ERR)) { g_errno = LINUX_EILSEQ; g->f.flags |= LINUX_IO_ERR; } /* ends inside a character */
      break;
    }
    char b = (char)c;
    size_t n = ps5_mbrtowc(&wc, &b, 1, &g->rd);
    if (n == (size_t)-2) continue;
    if (n == (size_t)-1) { g->rd.count = 0; g->f.flags |= LINUX_IO_ERR; } else r = (uint32_t)wc;
    break;
  }
  unlock(g);
  return r;
}
uint32_t ps5_getwc(struct guest_file* g) { return ps5_fgetwc(g); }
uint32_t ps5_putwc(int32_t wc, struct guest_file* g) {
  char b[8];
  lock(g);
  size_t n = ps5_wcrtomb(b, wc, NULL);
  if (n == (size_t)-1) g->f.flags |= LINUX_IO_ERR;
  uint32_t r = n != (size_t)-1 && put_bytes(g, b, n) == n ? (uint32_t)wc : LINUX_WEOF;
  unlock(g);
  return r;
}
uint32_t ps5_ungetwc(uint32_t wc, struct guest_file* g) {
  char b[8];
  if (wc == LINUX_WEOF) return wc;
  lock(g);
  size_t n = ps5_wcrtomb(b, (int32_t)wc, NULL);
  uint32_t r = n != (size_t)-1 && !unget(g, (uint8_t*)b, n) ? wc : LINUX_WEOF;
  unlock(g);
  return r;
}

/* ---- position ---- */
static int64_t tell(struct guest_file* g) {
  if (g->writing && g->append && g->f.write_ptr != g->f.write_base) ps5_lseek64(g->f.fileno, 0, SEEK_END);
  int64_t p = ps5_lseek64(g->f.fileno, 0, SEEK_CUR);
  if (p < 0) return p;
  return g->writing ? p + (g->f.write_ptr - g->f.write_base) : p - (int64_t)unread(g);
}
static int seek(struct guest_file* g, int64_t off, int whence) {
  if ((unsigned)whence > SEEK_END) { g_errno = LINUX_EINVAL; return -1; }
  if (g->writing) { if (flush(g)) return -1; }
  else if (whence != SEEK_END && !g->pushed && unread(g)) { /* often the target is in the buffer already */
    int64_t end = ps5_lseek64(g->f.fileno, 0, SEEK_CUR);
    if (end < 0) return -1;
    if (whence == SEEK_CUR) { off += end - (int64_t)unread(g); whence = SEEK_SET; }
    int64_t to = off - (end - (g->f.read_end - g->f.read_base));
    if (off >= 0 && to >= 0 && to < g->f.read_end - g->f.read_base) {
      g->f.read_ptr = g->f.read_base + to;
      g->f.flags &= ~LINUX_IO_EOF;
      g->rd.count = 0;
      return 0;
    }
  } else if (whence == SEEK_CUR) off -= (int64_t)unread(g);
  if (ps5_lseek64(g->f.fileno, off, whence) < 0) return -1;
  if (!g->writing) drop_read(g);
  g->rd.count = 0;
  g->f.flags &= ~LINUX_IO_EOF;
  return 0;
}
int64_t ps5_ftello64(struct guest_file* g) { lock(g); int64_t r = tell(g); unlock(g); return r; }
int64_t ps5_ftell(struct guest_file* g) { return ps5_ftello64(g); }
int ps5_fseeko64(struct guest_file* g, int64_t off, int whence) { lock(g); int r = seek(g, off, whence); unlock(g); return r; }
int ps5_fseek(struct guest_file* g, int64_t off, int whence) { return ps5_fseeko64(g, off, whence); }
void ps5_rewind(struct guest_file* g) { lock(g); seek(g, 0, SEEK_SET); g->f.flags &= ~LINUX_IO_ERR; unlock(g); }

/* ---- state ---- */
int ps5_feof(struct guest_file* g) { return !!(g->f.flags & LINUX_IO_EOF); }
int ps5_ferror(struct guest_file* g) { return !!(g->f.flags & LINUX_IO_ERR); }
void ps5_clearerr(struct guest_file* g) { lock(g); g->f.flags &= ~(LINUX_IO_EOF | LINUX_IO_ERR); unlock(g); }
int ps5_fileno(struct guest_file* g) {
  if (g->f.fileno < 0) { g_errno = LINUX_EBADF; return -1; }
  return g->f.fileno;
}
/* Buffered output goes out; a read buffer is given back to the descriptor. */
static int sync_file(struct guest_file* g) {
  if (g->writing) return flush(g);
  if (unread(g)) {
    int saved = g_errno;
    if (ps5_lseek64(g->f.fileno, -(int64_t)unread(g), SEEK_CUR) < 0) { g_errno = saved; return 0; } /* a pipe keeps its data */
    drop_read(g);
  }
  return 0;
}
int ps5_fflush(struct guest_file* g) {
  int r = 0;
  if (g) { lock(g); r = sync_file(g); unlock(g); return r; }
  pthread_mutex_lock(&all_lock);
  for (g = all; g; g = g->next) { lock(g); if (g->writing) r |= flush(g); unlock(g); }
  pthread_mutex_unlock(&all_lock);
  return r;
}
/* At exit: another thread may hold a lock for ever, so no waiting. */
void files_flush_all(void) {
  if (pthread_mutex_trylock(&all_lock)) return;
  for (struct guest_file* g = all; g; g = g->next) {
    if (__atomic_load_n(&g->owner, __ATOMIC_RELAXED) == (void*)files_private()) { if (g->writing) flush(g); continue; }
    if (pthread_mutex_trylock(&g->mutex)) continue;
    if (g->writing) flush(g);
    pthread_mutex_unlock(&g->mutex);
  }
  pthread_mutex_unlock(&all_lock);
}

static void free_buffer(struct guest_file* g) {
  ps5_free(g->buf);
  g->buf = NULL;
  g->size = 0;
  g->writing = g->pushed = 0;
  g->f.read_ptr = g->f.read_end = g->f.read_base = NULL;
  g->f.write_ptr = g->f.write_end = g->f.write_base = NULL;
}
int ps5_setvbuf(struct guest_file* restrict g, char* restrict buf, int mode, size_t n) {
  (void)buf; /* we always use our own memory */
  if ((unsigned)mode > LINUX_IONBF) { g_errno = LINUX_EINVAL; return -1; }
  lock(g);
  int r = sync_file(g);
  if (!r) {
    free_buffer(g);
    g->mode = mode;
    if (mode != LINUX_IONBF && n && n < 1 << 24) g->size = n;
  }
  unlock(g);
  return r;
}
void ps5_setbuf(struct guest_file* restrict g, char* restrict buf) { ps5_setvbuf(g, buf, buf ? LINUX_IOFBF : LINUX_IONBF, 8192); }

/* ---- open and close ---- */
static int parse_mode(const char* m, int* flags) {
  switch (*m) {
    case 'r': *flags = 0; break;
    case 'w': *flags = LINUX_O_WRONLY | LINUX_O_CREAT | LINUX_O_TRUNC; break;
    case 'a': *flags = LINUX_O_WRONLY | LINUX_O_CREAT | LINUX_O_APPEND; break;
    default: g_errno = LINUX_EINVAL; return -1;
  }
  for (int i = 1; i < 7 && m[i] && m[i] != ','; ++i) {
    if (m[i] == '+') *flags = (*flags & ~LINUX_O_ACCMODE) | LINUX_O_RDWR;
    else if (m[i] == 'x') *flags |= LINUX_O_EXCL;
    else if (m[i] == 'e') *flags |= LINUX_O_CLOEXEC;
  }
  return 0;
}
static void set_mode(struct guest_file* g, int flags) {
  int a = flags & LINUX_O_ACCMODE;
  g->can_read = a != LINUX_O_WRONLY;
  g->can_write = a != 0;
  g->append = !!(flags & LINUX_O_APPEND);
}
static struct guest_file* make(int fd, int flags) {
  struct guest_file* g = ps5_calloc(1, sizeof *g);
  if (!g) return NULL;
  g->f.flags = (int)LINUX_IO_MAGIC;
  g->f.fileno = fd;
  g->mode = -1;
  set_mode(g, flags);
  pthread_mutex_init(&g->mutex, NULL);
  pthread_mutex_lock(&all_lock);
  g->next = all;
  all->prev = g; /* never empty: the standard files stay */
  all = g;
  pthread_mutex_unlock(&all_lock);
  return g;
}
struct guest_file* ps5_fopen64(const char* restrict path, const char* restrict mode) {
  int flags;
  if (parse_mode(mode, &flags)) return NULL;
  int fd = ps5_open64(path, flags, 0666);
  if (fd < 0) return NULL;
  struct guest_file* g = make(fd, flags);
  if (!g) ps5_close(fd);
  else if (g->append && !g->can_read) ps5_lseek64(fd, 0, SEEK_END); /* like glibc; "a+" reads from the start */
  return g;
}
struct guest_file* ps5_fopen(const char* restrict path, const char* restrict mode) { return ps5_fopen64(path, mode); }
struct guest_file* ps5_fdopen(int fd, const char* mode) {
  int flags, have;
  if (parse_mode(mode, &flags)) return NULL;
  if ((have = ps5_fcntl64(fd, LINUX_F_GETFL, 0)) < 0) return NULL;
  int a = have & LINUX_O_ACCMODE, want = flags & LINUX_O_ACCMODE;
  if (a != LINUX_O_RDWR && a != want) { g_errno = LINUX_EINVAL; return NULL; }
  if ((flags & LINUX_O_APPEND) && !(have & LINUX_O_APPEND) && ps5_fcntl64(fd, LINUX_F_SETFL, have | LINUX_O_APPEND) < 0) return NULL;
  return make(fd, flags | (have & LINUX_O_APPEND));
}
static void free_all(struct guest_file* g) {
  free_buffer(g);
  g->rd.count = 0;
  if (g->remove_path) { ps5_unlink(g->remove_path); ps5_free(g->remove_path); g->remove_path = NULL; }
}
int ps5_fclose(struct guest_file* g) {
  if (!g->fixed) {
    pthread_mutex_lock(&all_lock);
    if (g->prev) g->prev->next = g->next; else all = g->next;
    if (g->next) g->next->prev = g->prev;
    pthread_mutex_unlock(&all_lock);
  }
  lock(g);
  int r = sync_file(g) ? LINUX_EOF : 0;
  if (g->f.fileno >= 0 && ps5_close(g->f.fileno)) r = LINUX_EOF;
  g->f.fileno = -1;
  free_all(g);
  if (g->fixed) g->can_read = g->can_write = 0;
  const int keep = g->fixed;
  unlock(g);
  if (keep) return r;
  pthread_mutex_destroy(&g->mutex);
  ps5_free(g);
  return r;
}
struct guest_file* ps5_freopen64(const char* restrict path, const char* restrict mode, struct guest_file* restrict g) {
  int flags, fd = -1, old = g->f.fileno;
  if (parse_mode(mode, &flags)) { ps5_fclose(g); g_errno = LINUX_EINVAL; return NULL; }
  lock(g);
  sync_file(g);
  free_all(g);
  g->f.flags = (int)LINUX_IO_MAGIC;
  g->mode = g == &std[2] ? LINUX_IONBF : -1;
  if (path) fd = ps5_open64(path, flags, 0666);
  else { /* only another mode for the same file */
    int have = old < 0 ? -1 : ps5_fcntl64(old, LINUX_F_GETFL, 0);
    int a = have & LINUX_O_ACCMODE, want = flags & LINUX_O_ACCMODE;
    if (have < 0 || (a != LINUX_O_RDWR && a != want)) g_errno = LINUX_EBADF;
    else { fd = old; ps5_fcntl64(fd, LINUX_F_SETFL, (have & ~LINUX_O_APPEND) | (flags & LINUX_O_APPEND)); }
  }
  if (fd >= 0 && old >= 0 && fd != old) { /* keep the number */
    if (dup2(fd, old) >= 0) { cache_dup2(fd, old); ps5_close(fd); fd = old; } else ps5_close(old);
  }
  int e = g_errno;
  if (fd >= 0) { g->f.fileno = fd; set_mode(g, flags); }
  unlock(g);
  if (fd >= 0) return g;
  ps5_fclose(g);
  g_errno = e;
  return NULL;
}
struct guest_file* ps5_tmpfile64(void) {
  char path[] = "/tmp/tmpf-XXXXXX";
  int fd = ps5_mkstemp64(path);
  if (fd < 0) return NULL;
  int gone = !ps5_unlink(path);
  struct guest_file* g = make(fd, LINUX_O_RDWR);
  if (!g) { ps5_close(fd); if (!gone) ps5_unlink(path); return NULL; }
  if (!gone) g->remove_path = ps5_strdup(path);
  return g;
}

/* Before another program is started in this process (tests): the standard files as new. */
void files_locale_reset(void);
void files_reset(void) {
  files_locale_reset();
  for (int i = 0; i < 3; ++i) {
    struct guest_file* g = &std[i];
    free_buffer(g);
    g->rd.count = 0;
    g->f.flags = (int)LINUX_IO_MAGIC;
    g->f.fileno = i;
    g->mode = i == 2 ? LINUX_IONBF : -1;
    g->can_read = i == 0;
    g->can_write = i > 0;
    g->append = 0;
    g->owner = NULL;
    g->depth = 0;
    pthread_mutex_init(&g->mutex, NULL);
  }
  std[0].prev = NULL; /* files that the last program left open are forgotten */
  std[2].next = NULL;
  all = &std[0];
  pthread_mutex_init(&all_lock, NULL);
}
