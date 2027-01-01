// SPDX-License-Identifier: GPL-3.0-or-later
/* A small "console" on the PC for the files area. The tests link the very objects
 * that prospero-clang makes for the PS5 (with FreeBSD numbers and structures);
 * build.sh renames their system calls to bsd_*, which are these functions. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "core.h"

static __thread struct guest_thread block;
struct guest_thread* files_test_self(void) { return &block; }
static __thread int bsd_errno;
int* bsd___error(void) { return &bsd_errno; }
/* Linux result -> FreeBSD errno */
static long out(long r) { if (r < 0) bsd_errno = host_errno(errno); return r; }

/* ---- core ---- */
const char* g_guest_path = "/data/rs3-native/client/prog";
int files_test_logs;
void core_log(const char* f, ...) { __atomic_add_fetch(&files_test_logs, 1, __ATOMIC_RELAXED); if (getenv("SHOW")) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); } }
void core_die(const char* f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); _exit(99); }
void* ps5_malloc(size_t n) { return malloc(n); }
void* ps5_calloc(size_t n, size_t s) { return calloc(n, s); }
void* ps5_realloc(void* p, size_t n) { return realloc(p, n); }
void ps5_free(void* p) { free(p); }
void* ps5_memalign(size_t a, size_t n) { return memalign(a, n); }
const char* core_getenv(const char* n) { return getenv(n); }
void core_random(void* p, size_t n) { for (size_t i = 0; i < n; i += 256) if (getentropy((char*)p + i, n - i < 256 ? n - i : 256)) abort(); }
void* core_import(const char* name) { return strcmp(name, "mktime") ? NULL : (void*)mktime; }

/* ---- locks: one pointer, NULL = not made yet ---- */
static pthread_mutex_t* mutex(void** m) {
  void* have = __atomic_load_n(m, __ATOMIC_ACQUIRE);
  if (!have) {
    pthread_mutex_t* n = calloc(1, sizeof *n);
    if (__atomic_compare_exchange_n(m, &have, n, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return n;
    free(n);
  }
  return have;
}
int bsd_pthread_mutex_init(void** m, const void* a) { (void)a; *m = NULL; return 0; }
int bsd_pthread_mutex_destroy(void** m) { free(*m); *m = NULL; return 0; }
int bsd_pthread_mutex_lock(void** m) { return pthread_mutex_lock(mutex(m)); }
int bsd_pthread_mutex_trylock(void** m) { return pthread_mutex_trylock(mutex(m)); }
int bsd_pthread_mutex_unlock(void** m) { return pthread_mutex_unlock(mutex(m)); }

/* ---- files ---- */
static const int flags[][2] = {{0x200, O_CREAT}, {0x800, O_EXCL}, {0x8000, O_NOCTTY}, {0x400, O_TRUNC}, {8, O_APPEND}, {4, O_NONBLOCK}, {0x40, O_ASYNC},
  {0x80, O_SYNC}, {0x10000, O_DIRECT}, {0x20000, O_DIRECTORY}, {0x100, O_NOFOLLOW}, {0x100000, O_CLOEXEC}};
static int from_bsd(int f) {
  int r = f & 3, left = f & ~3;
  for (size_t i = 0; i < sizeof flags / sizeof *flags; ++i) if (f & flags[i][0]) { r |= flags[i][1]; left &= ~flags[i][0]; }
  if (left) { fprintf(stderr, "unknown FreeBSD open flags %#x\n", left); abort(); }
  return r;
}
static int to_bsd(int f) {
  int r = f & 3;
  for (size_t i = 0; i < sizeof flags / sizeof *flags; ++i) if ((f & flags[i][1]) == flags[i][1]) r |= flags[i][0];
  return r;
}
int bsd_open(const char* p, int f, ...) {
  va_list a;
  va_start(a, f);
  int mode = f & 0x200 ? va_arg(a, int) : 0;
  va_end(a);
  int fd = (int)out(open(p, from_bsd(f), mode));
  if (fd < 0 && errno == ELOOP && (f & 0x100)) bsd_errno = 31; /* FreeBSD: EMLINK */
  return fd;
}
int bsd_close(int fd) { return (int)out(close(fd)); }
long bsd_read(int fd, void* p, size_t n) { return out(read(fd, p, n)); }
long bsd_write(int fd, const void* p, size_t n) { return out(write(fd, p, n)); }
long bsd_lseek(int fd, long off, int w) { return out(lseek(fd, off, w)); }
int bsd_fsync(int fd) { return (int)out(fsync(fd)); }
int bsd_ftruncate(int fd, long n) { return (int)out(ftruncate(fd, n)); }
int bsd_dup2(int a, int b) { return (int)out(dup2(a, b)); }
int bsd_fcntl(int fd, int cmd, long arg) {
  switch (cmd) {
    case 0: return (int)out(fcntl(fd, F_DUPFD, arg));
    case 17: return (int)out(fcntl(fd, F_DUPFD_CLOEXEC, arg));
    case 1: return (int)out(fcntl(fd, F_GETFD));
    case 2: return (int)out(fcntl(fd, F_SETFD, arg));
    case 3: { int r = (int)out(fcntl(fd, F_GETFL)); return r < 0 ? r : to_bsd(r); }
    case 4: return (int)out(fcntl(fd, F_SETFL, from_bsd((int)arg)));
  }
  fprintf(stderr, "unexpected FreeBSD fcntl %d\n", cmd);
  abort();
}
struct bsd_stat {
  uint32_t dev, ino;
  uint16_t mode, nlink;
  uint32_t uid, gid, rdev;
  int64_t atim[2], mtim[2], ctim[2], size, blocks;
  uint32_t blksize, flags, gen;
  int32_t spare;
  int64_t birth[2];
};
_Static_assert(sizeof(struct bsd_stat) == 120, "FreeBSD 11 struct stat");
static int give(int r, const struct stat* s, struct bsd_stat* b) {
  if (r) return (int)out(r);
  *b = (struct bsd_stat){(uint32_t)s->st_dev, (uint32_t)s->st_ino, (uint16_t)s->st_mode, (uint16_t)s->st_nlink, s->st_uid, s->st_gid, (uint32_t)s->st_rdev,
    {s->st_atim.tv_sec, s->st_atim.tv_nsec}, {s->st_mtim.tv_sec, s->st_mtim.tv_nsec}, {s->st_ctim.tv_sec, s->st_ctim.tv_nsec},
    s->st_size, s->st_blocks, (uint32_t)s->st_blksize, 0, 0, 0, {1, 2}};
  return 0;
}
int bsd_stat(const char* p, struct bsd_stat* b) { struct stat s; return give(stat(p, &s), &s, b); }
int bsd_lstat(const char* p, struct bsd_stat* b) { struct stat s; return give(lstat(p, &s), &s, b); }
int bsd_fstat(int fd, struct bsd_stat* b) { struct stat s; return give(fstat(fd, &s), &s, b); }
int bsd_access(const char* p, int m) { return (int)out(access(p, m)); }
int bsd_chmod(const char* p, unsigned m) { return (int)out(chmod(p, m & 0xffff)); }
int bsd_fchmod(int fd, unsigned m) { return (int)out(fchmod(fd, m & 0xffff)); }
int bsd_utimes(const char* p, const struct timeval* t) { return (int)out(utimes(p, t)); }
int bsd_unlink(const char* p) {
  int r = (int)out(unlink(p));
  if (r && errno == EISDIR) bsd_errno = 1; /* FreeBSD: EPERM */
  return r;
}
int bsd_rename(const char* a, const char* b) { return (int)out(rename(a, b)); }
int bsd_mkdir(const char* p, unsigned m) { return (int)out(mkdir(p, m & 0xffff)); }
int bsd_rmdir(const char* p) { return (int)out(rmdir(p)); }

/* the net area */
int is_socket(int fd) { struct stat s; return !fstat(fd, &s) && S_ISSOCK(s.st_mode); }
int net_get_nonblock(int fd) { int f = (int)out(fcntl(fd, F_GETFL)); return f < 0 ? f : !!(f & O_NONBLOCK); }
int net_set_nonblock(int fd, int on) { return (int)out(fcntl(fd, F_SETFL, on ? O_NONBLOCK : 0)); }

/* FreeBSD 11: u32 number, u16 record, u8 type, u8 name length, name; records of 4 bytes */
int bsd_getdents(int fd, char* buf, size_t n) {
  char in[8192];
  long got = syscall(SYS_getdents64, fd, in, sizeof in < n / 2 ? sizeof in : n / 2);
  if (got <= 0) return (int)out(got);
  char* o = buf;
  for (long i = 0; i < got;) {
    struct dirent64* d = (struct dirent64*)(in + i);
    size_t len = strlen(d->d_name), rec = (8 + len + 1 + 3) & ~3ul;
    uint32_t ino = (uint32_t)d->d_ino | 1;
    uint16_t r16 = (uint16_t)rec;
    memset(o, 0, rec);
    memcpy(o, &ino, 4);
    memcpy(o + 4, &r16, 2);
    o[6] = (char)d->d_type;
    o[7] = (char)len;
    memcpy(o + 8, d->d_name, len);
    o += rec;
    i += d->d_reclen;
  }
  return (int)(o - buf);
}
/* src/ps5/net_log.c */
void net_log_close(int fd) { (void)fd; }
void net_log_data(int fd, int sending, int64_t n, int error) { (void)fd; (void)sending; (void)n; (void)error; }

/* ---- disk.c: has its own test ---- */
long bsd_write(int, const void*, size_t);
long bsd_read(int, void*, size_t);
int bsd_fsync(int);
void disk_opened(int fd) { (void)fd; }
void disk_closed(int fd) { (void)fd; }
int64_t disk_write(int fd, const void* p, size_t n) { return bsd_write(fd, p, n); }
int64_t disk_read(int fd, void* p, size_t n) { return bsd_read(fd, p, n); }
int disk_sync(int fd) { return bsd_fsync(fd); }
/* The write cache is the real one: this thread writes out as often as it can, so that every order of things happens. */
size_t cache_step(int64_t now, int64_t age);
static void* write_out(void* unused) { (void)unused; for (int64_t i = 0;; ++i) { cache_step(i, i % 3); usleep(50); } return NULL; }
__attribute__((constructor)) static void write_out_start(void) { pthread_t t; if (!getenv("NO_STEP")) pthread_create(&t, NULL, write_out, NULL); }
