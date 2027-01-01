// SPDX-License-Identifier: GPL-3.0-or-later
/* File descriptors, stat, folders. Descriptor numbers are the console's own. */
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <stdio.h>
#include <unistd.h>
#include "disk.h"
#include "files.h"
#include "files_cache.h"
#include "files_internal.h"
#include "net.h"

#define PATH(name, guest) char name##_buf[1024]; const char* name = files_host_path(guest, name##_buf); if (!name) return -1

/* ---- our own devices: a normal descriptor with a mark ---- */
enum { DEV_NONE, DEV_NULL, DEV_ZERO, DEV_RANDOM, DEV_URANDOM };
#define MAX_FD 4096
static uint8_t device[MAX_FD];
static uint8_t close_on_exec[MAX_FD]; /* only remembered: nothing is ever executed, and the console refuses the call */

/* The console refuses lstat() to apps (EPERM). They cannot make symbolic links either, so stat() says the same. */
int files_lstat(const char* p, struct stat* h) {
  if (!lstat(p, h)) return 0;
  return errno == EPERM || errno == ENOSYS ? stat(p, h) : -1;
}
static int device_of(int fd) { return (unsigned)fd < MAX_FD ? __atomic_load_n(&device[fd], __ATOMIC_ACQUIRE) : DEV_NONE; }
static int device_by_path(const char* p) {
  if (!p || ps5_strncmp(p, "/dev/", 5)) return DEV_NONE;
  p += 5;
  return !ps5_strcmp(p, "null") ? DEV_NULL : !ps5_strcmp(p, "zero") ? DEV_ZERO : !ps5_strcmp(p, "random") ? DEV_RANDOM :
         !ps5_strcmp(p, "urandom") ? DEV_URANDOM : DEV_NONE;
}
static int device_open(int dev, int host_flags) {
  char name[] = "/tmp/.device", p[1024];
  if (!files_host_path(name, p)) return -1;
  int fd = open(p, O_RDWR | O_CREAT | (host_flags & O_CLOEXEC), 0600);
  if (fd < 0) return guest_fail();
  if (fd >= MAX_FD) { close(fd); g_errno = LINUX_EMFILE; return -1; }
  __atomic_store_n(&device[fd], (uint8_t)dev, __ATOMIC_RELEASE);
  return fd;
}
static void device_stat(int dev, struct linux_stat* st) {
  static const uint8_t minor[] = {0, 3, 5, 8, 9};
  ps5_memset(st, 0, sizeof *st);
  st->st_dev = 5;
  st->st_ino = (uint64_t)dev + 3;
  st->st_nlink = 1;
  st->st_mode = 0020666;
  st->st_rdev = 1 << 8 | minor[dev];
  st->st_blksize = 4096;
}

/* ---- open flags ---- */
static const struct { int linux_bit, host_bit; } flag_map[] = {
  {LINUX_O_CREAT, O_CREAT}, {LINUX_O_EXCL, O_EXCL}, {LINUX_O_NOCTTY, O_NOCTTY}, {LINUX_O_TRUNC, O_TRUNC}, {LINUX_O_APPEND, O_APPEND},
  {LINUX_O_NONBLOCK, O_NONBLOCK}, {LINUX_O_ASYNC, O_ASYNC}, {LINUX_O_DIRECT, O_DIRECT}, {LINUX_O_DIRECTORY, O_DIRECTORY},
  {LINUX_O_NOFOLLOW, O_NOFOLLOW}, {LINUX_O_CLOEXEC, O_CLOEXEC}, {LINUX_O_DSYNC, O_FSYNC}, {LINUX_O_SYNC, O_FSYNC}};
#define FLAGS (sizeof flag_map / sizeof *flag_map)
static int host_flags(int f) {
  int r = f & LINUX_O_ACCMODE;
  for (size_t i = 0; i < FLAGS; ++i) if ((f & flag_map[i].linux_bit) == flag_map[i].linux_bit) r |= flag_map[i].host_bit;
  return r;
}
static int linux_flags(int f) {
  int r = f & O_ACCMODE;
  for (size_t i = 0; i < FLAGS; ++i) if (f & flag_map[i].host_bit) r |= flag_map[i].linux_bit;
  return r;
}
static int do_open(const char* path, int flags, unsigned mode) {
  if ((flags & LINUX_O_PATH) || (flags & LINUX_O_TMPFILE) == LINUX_O_TMPFILE || (flags & 3) == 3) {
    CORE_LOG_ONCE("open: flags %#x are not supported", (unsigned)flags);
    g_errno = (flags & LINUX_O_TMPFILE) == LINUX_O_TMPFILE ? LINUX_EOPNOTSUPP : LINUX_EINVAL;
    return -1;
  }
  int dev = device_by_path(path), h = host_flags(flags);
  if (dev) return device_open(dev, h);
  PATH(p, path);
  int cut = (h & O_TRUNC) && (h & O_ACCMODE) != O_RDONLY; /* the cache empties it */
  int fd = open(p, cut ? h & ~O_TRUNC : h, mode & 07777);
  if (fd < 0) { /* where the console's answer has another meaning */
    int e = errno;
    guest_fail();
    if (e == EMLINK && (flags & LINUX_O_NOFOLLOW)) g_errno = LINUX_ELOOP;
    return -1;
  }
  if (cache_opened(fd, p, h, cut)) { guest_fail(); cache_closed(fd); close(fd); return -1; }
  return fd;
}
int ps5_open64(const char* path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  unsigned mode = flags & LINUX_O_CREAT ? va_arg(ap, unsigned) : 0;
  va_end(ap);
  return do_open(path, flags, mode);
}
int ps5_open(const char* path, int flags, ...) {
  va_list ap;
  va_start(ap, flags);
  unsigned mode = flags & LINUX_O_CREAT ? va_arg(ap, unsigned) : 0;
  va_end(ap);
  return do_open(path, flags, mode);
}
int ps5___open64_2(const char* path, int flags) {
  if (flags & LINUX_O_CREAT) files_overflow("open64 with O_CREAT but without a mode");
  return do_open(path, flags, 0);
}
int ps5_close(int fd) {
  net_log_close(fd);
  cache_closed(fd);
  if ((unsigned)fd < MAX_FD) { __atomic_store_n(&device[fd], DEV_NONE, __ATOMIC_RELEASE); close_on_exec[fd] = 0; }
  return (int)guest_result(close(fd));
}

/* ---- data ---- */
#define MAX_IO 0x7ffff000u /* Linux cuts longer requests to this */
int64_t ps5_read(int fd, void* p, size_t n) {
  if (n > MAX_IO) n = MAX_IO;
  switch (device_of(fd)) {
    case DEV_NONE: {
      int64_t r = guest_result(cache_has(fd) ? cache_read(fd, p, n) : disk_read(fd, p, n));
      net_log_data(fd, 0, r, r < 0 ? g_errno : 0);
      return r;
    }
    case DEV_NULL: return 0;
    case DEV_ZERO: ps5_memset(p, 0, n); return (int64_t)n;
    default:
      core_random(p, n);
      return (int64_t)n;
  }
}
/* Where the program's output (1 and 2) goes; the PS5 does not let an app replace them with dup2. */
int files_output = -1;
int64_t ps5_write(int fd, const void* p, size_t n) {
  if (files_output >= 0 && (fd == 1 || fd == 2)) fd = files_output;
  if (n > MAX_IO) n = MAX_IO;
  if (device_of(fd)) return (int64_t)n;
  int64_t r = guest_result(cache_has(fd) ? cache_write(fd, p, n) : disk_write(fd, p, n));
  net_log_data(fd, 1, r, r < 0 ? g_errno : 0);
  return r;
}
int64_t ps5_lseek64(int fd, int64_t off, int whence) { return device_of(fd) ? 0 : guest_result(cache_has(fd) ? cache_seek(fd, off, whence) : lseek(fd, off, whence)); }
int64_t ps5_lseek(int fd, int64_t off, int whence) { return ps5_lseek64(fd, off, whence); }
int ps5_fsync(int fd) {
  if (device_of(fd)) { g_errno = LINUX_EINVAL; return -1; }
  return (int)guest_result(cache_has(fd) ? cache_sync(fd) : disk_sync(fd));
}
int ps5_ftruncate64(int fd, int64_t n) {
  if (device_of(fd)) { g_errno = LINUX_EINVAL; return -1; }
  return (int)guest_result(cache_has(fd) ? cache_truncate(fd, n) : ftruncate(fd, n));
}

/* ---- attributes ---- */
static void convert(const struct stat* h, struct linux_stat* l) {
  ps5_memset(l, 0, sizeof *l);
  l->st_dev = (uint64_t)h->st_dev;
  l->st_ino = h->st_ino;
  l->st_nlink = S_ISREG(h->st_mode) ? 1 : h->st_nlink; /* apps cannot make more; SQLite looks at it */
  l->st_mode = h->st_mode;
  l->st_uid = h->st_uid;
  l->st_gid = h->st_gid;
  l->st_rdev = (uint64_t)h->st_rdev;
  l->st_size = S_ISREG(h->st_mode) ? cache_size((uint64_t)h->st_dev, (uint64_t)h->st_ino, h->st_size) : h->st_size;
  l->st_blksize = h->st_blksize;
  l->st_blocks = h->st_blocks;
  l->st_atim[0] = h->st_atim.tv_sec; l->st_atim[1] = h->st_atim.tv_nsec;
  l->st_mtim[0] = h->st_mtim.tv_sec; l->st_mtim[1] = h->st_mtim.tv_nsec;
  l->st_ctim[0] = h->st_ctim.tv_sec; l->st_ctim[1] = h->st_ctim.tv_nsec;
}
static int check_ver(int ver) { if (ver == 0 || ver == 1) return 0; g_errno = LINUX_EINVAL; return -1; }
int ps5___fxstat64(int ver, int fd, struct linux_stat* st) {
  struct stat h;
  if (check_ver(ver)) return -1;
  if (device_of(fd)) { device_stat(device_of(fd), st); return 0; }
  if (files_output >= 0 && (fd == 1 || fd == 2)) fd = files_output;
  if (fstat(fd, &h)) return guest_fail();
  convert(&h, st);
  return 0;
}
static int by_path(int ver, const char* path, struct linux_stat* st, int follow) {
  struct stat h;
  if (check_ver(ver)) return -1;
  if (device_by_path(path)) { device_stat(device_by_path(path), st); return 0; }
  PATH(p, path);
  if (follow ? stat(p, &h) : files_lstat(p, &h)) return guest_fail();
  convert(&h, st);
  return 0;
}
int ps5___xstat64(int ver, const char* path, struct linux_stat* st) { return by_path(ver, path, st, 1); }
int ps5___lxstat64(int ver, const char* path, struct linux_stat* st) { return by_path(ver, path, st, 0); }
int ps5___fxstat(int ver, int fd, struct linux_stat* st) { return ps5___fxstat64(ver, fd, st); }
int ps5___xstat(int ver, const char* path, struct linux_stat* st) { return by_path(ver, path, st, 1); }
int ps5___lxstat(int ver, const char* path, struct linux_stat* st) { return by_path(ver, path, st, 0); }

int ps5_access(const char* path, int mode) {
  if (mode & ~7) { g_errno = LINUX_EINVAL; return -1; }
  if (device_by_path(path)) { if (mode & 1) { g_errno = LINUX_EACCES; return -1; } return 0; }
  PATH(p, path);
  if (!access(p, mode)) return 0;
  /* The PS5 refuses this call to apps (found 2026-12-31): then the mode bits decide. */
  int e = errno;
  struct stat st;
  if (stat(p, &st)) return (int)guest_fail();
  if (e == EACCES || e == EROFS || (mode & R_OK && !(st.st_mode & 0444)) || (mode & W_OK && !(st.st_mode & 0222)) || (mode & X_OK && !(st.st_mode & 0111))) { errno = e == EROFS ? EROFS : EACCES; return (int)guest_fail(); }
  return 0;
}
int ps5_chmod(const char* path, unsigned mode) { PATH(p, path); return (int)guest_result(chmod(p, mode & 07777)); }
int ps5_fchmod(int fd, unsigned mode) { return (int)guest_result(fchmod(fd, mode & 07777)); }
/* The console gives apps no fchown: only "change nothing" can succeed. */
int ps5_fchown(int fd, unsigned uid, unsigned gid) {
  struct linux_stat st;
  if (ps5___fxstat64(1, fd, &st)) return -1;
  if ((uid == ~0u || uid == st.st_uid) && (gid == ~0u || gid == st.st_gid)) return 0;
  g_errno = LINUX_EPERM;
  return -1;
}
int ps5_utimes(const char* path, const struct linux_timeval t[2]) { /* struct timeval is the same */
  PATH(p, path);
  return (int)guest_result(utimes(p, (const struct timeval*)t));
}

/* ---- names ---- */
int ps5_unlink(const char* path) {
  PATH(p, path);
  if (!unlink(p)) return 0;
  int e = errno;
  struct stat h;
  guest_fail();
  if (e == EPERM && !files_lstat(p, &h) && S_ISDIR(h.st_mode)) g_errno = LINUX_EISDIR;
  return -1;
}
int ps5_rmdir(const char* path) { PATH(p, path); return (int)guest_result(rmdir(p)); }
int ps5_remove(const char* path) {
  int r = ps5_unlink(path);
  return r && g_errno == LINUX_EISDIR ? ps5_rmdir(path) : r;
}
int ps5_rename(const char* from, const char* to) { PATH(a, from); PATH(b, to); return (int)guest_result(rename(a, b)); }
int ps5_mkdir(const char* path, unsigned mode) { PATH(p, path); return (int)guest_result(mkdir(p, mode & 01777)); }
int ps5_mkfifo(const char* path, unsigned mode) { /* no such call for apps; like a Linux file system without pipes */
  (void)mode;
  CORE_LOG_ONCE("mkfifo(%.200s) refused", path ? path : "NULL");
  g_errno = LINUX_EPERM;
  return -1;
}
int ps5_mkstemp64(char* path) {
  static const char set[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
  size_t n = ps5_strlen(path);
  if (n < 6 || ps5_strcmp(path + n - 6, "XXXXXX")) { g_errno = LINUX_EINVAL; return -1; }
  for (int tries = 0; tries < 100; ++tries) {
    uint8_t r[6];
    core_random(r, sizeof r);
    for (int i = 0; i < 6; ++i) path[n - 6 + (size_t)i] = set[r[i] % 62];
    int fd = ps5_open64(path, LINUX_O_RDWR | LINUX_O_CREAT | LINUX_O_EXCL, 0600);
    if (fd >= 0) return fd;
    if (g_errno != LINUX_EEXIST) break;
  }
  int e = g_errno;
  ps5_memcpy(path + n - 6, "XXXXXX", 6);
  g_errno = e;
  return -1;
}

/* ---- fcntl ----
 * Record locks belong to the process, and only this process uses the files. By
 * POSIX a process never conflicts with its own locks: every valid request is
 * granted, and F_GETLK always reports "free". So nothing has to be remembered
 * and the console's own locks (which apps may not be allowed to use) are not
 * needed. SQLite does its own bookkeeping between connections of one process. */
static int lock_request(int fd, int cmd, struct linux_flock* l) {
  struct stat h;
  int64_t start;
  if (!l) { g_errno = LINUX_EFAULT; return -1; }
  if (fstat(fd, &h)) return guest_fail();
  if (l->l_type < LINUX_F_RDLCK || l->l_type > LINUX_F_UNLCK) { g_errno = LINUX_EINVAL; return -1; }
  if (cmd == LINUX_F_GETLK && l->l_type == LINUX_F_UNLCK) { g_errno = LINUX_EINVAL; return -1; }
  if (l->l_whence == SEEK_SET) start = 0;
  else if (l->l_whence == SEEK_CUR) { start = ps5_lseek64(fd, 0, SEEK_CUR); if (start < 0) return guest_fail(); }
  else if (l->l_whence == SEEK_END) start = cache_size((uint64_t)h.st_dev, (uint64_t)h.st_ino, h.st_size);
  else { g_errno = LINUX_EINVAL; return -1; }
  if (__builtin_add_overflow(start, l->l_start, &start)) { g_errno = LINUX_EOVERFLOW; return -1; }
  if (start < 0 || (l->l_len < 0 && start + l->l_len < 0)) { g_errno = LINUX_EINVAL; return -1; }
  if (cmd == LINUX_F_GETLK) { l->l_type = LINUX_F_UNLCK; return 0; }
  int mode = fcntl(fd, F_GETFL, 0) & O_ACCMODE;
  if ((l->l_type == LINUX_F_RDLCK && mode == O_WRONLY) || (l->l_type == LINUX_F_WRLCK && mode == O_RDONLY)) { g_errno = LINUX_EBADF; return -1; }
  return 0;
}
int ps5_fcntl64(int fd, int cmd, ...) {
  va_list ap;
  va_start(ap, cmd);
  void* arg = va_arg(ap, void*);
  va_end(ap);
  int n = (int)(intptr_t)arg, r;
  if (cmd >= LINUX_F_GETFD && cmd <= LINUX_F_SETFL && is_socket(fd)) switch (cmd) { /* the console may refuse fcntl() here */
    case LINUX_F_GETFL: r = net_get_nonblock(fd); return r < 0 ? guest_fail() : LINUX_O_RDWR | (r ? LINUX_O_NONBLOCK : 0);
    case LINUX_F_SETFL: return net_set_nonblock(fd, !!(n & LINUX_O_NONBLOCK)) < 0 ? guest_fail() : 0;
    default: return 0; /* close-on-exec: nothing is ever executed */
  }
  switch (cmd) {
    case LINUX_F_DUPFD: case LINUX_F_DUPFD_CLOEXEC:
      if (cache_has(fd) && cache_forget(fd)) return guest_fail(); /* both share one place in the file */
      r = fcntl(fd, cmd == LINUX_F_DUPFD ? F_DUPFD : F_DUPFD_CLOEXEC, n);
      if (r < 0) return guest_fail();
      if (r < MAX_FD) __atomic_store_n(&device[r], (uint8_t)device_of(fd), __ATOMIC_RELEASE);
      else if (device_of(fd)) { close(r); g_errno = LINUX_EMFILE; return -1; }
      return r;
    case LINUX_F_GETFD: case LINUX_F_SETFD:
      r = cmd == LINUX_F_GETFD ? fcntl(fd, F_GETFD, 0) : fcntl(fd, F_SETFD, n & 1);
      if (r >= 0 && !((unsigned)fd < MAX_FD && close_on_exec[fd])) return r;
      if (r < 0 && (errno == EBADF || fcntl(fd, F_GETFL, 0) < 0)) return guest_fail();
      if ((unsigned)fd >= MAX_FD) return 0; /* the console refused it */
      if (cmd == LINUX_F_GETFD) return close_on_exec[fd];
      close_on_exec[fd] = n & 1;
      return 0;
    case LINUX_F_GETFL: r = fcntl(fd, F_GETFL, 0); return r < 0 ? guest_fail() : linux_flags(r);
    case LINUX_F_SETFL:
      if (cache_has(fd) && cache_forget(fd)) return guest_fail();
      /* only these can be changed later; Linux ignores the others */
      return (int)guest_result(fcntl(fd, F_SETFL, host_flags(n & (LINUX_O_APPEND | LINUX_O_NONBLOCK | LINUX_O_ASYNC | LINUX_O_DIRECT))));
    case LINUX_F_GETLK: case LINUX_F_SETLK: case LINUX_F_SETLKW: return lock_request(fd, cmd, arg);
  }
  CORE_LOG_ONCE("fcntl: command %d is not supported", cmd);
  g_errno = LINUX_EINVAL;
  return -1;
}

/* ---- folders ---- */
struct folder {
  int fd, at, end;
  int64_t index;
  struct linux_dirent64 entry;
  char* buf;
};
int ps5_closedir(struct folder* d);
void* ps5_opendir(const char* path) {
  int fd = ps5_open64(path, LINUX_O_DIRECTORY | LINUX_O_CLOEXEC);
  if (fd < 0) return NULL;
  struct linux_stat st;
  if (ps5___fxstat64(1, fd, &st) || (st.st_mode & 0170000) != 0040000) { ps5_close(fd); g_errno = LINUX_ENOTDIR; return NULL; }
  struct folder* d = ps5_memalign(16, sizeof *d);
  if (!d) { ps5_close(fd); return NULL; }
  d->fd = fd;
  d->at = d->end = 0;
  d->index = 0;
  /* All of it at once: on the console, deleting while reading moves the rest of the folder. */
  enum { STEP = 16384 };
  d->buf = NULL;
  for (int room = 0;;) {
    if (room - d->end < STEP) {
      char* more = ps5_realloc(d->buf, (size_t)(room += room + STEP));
      if (!more) { ps5_closedir(d); g_errno = LINUX_ENOMEM; return NULL; }
      d->buf = more;
    }
    int n = getdents(fd, d->buf + d->end, STEP);
    if (n < 0) { int e = linux_errno(errno); ps5_closedir(d); g_errno = e; return NULL; }
    if (!n) break;
    d->end += n;
  }
  return d;
}
struct linux_dirent64* ps5_readdir64(struct folder* d) {
  for (;;) {
    if (d->at >= d->end) return NULL;
    const struct dirent* h = (const struct dirent*)(d->buf + d->at);
    if (h->d_reclen < offsetof(struct dirent, d_name) || h->d_reclen > d->end - d->at) { g_errno = LINUX_EIO; d->at = d->end; return NULL; }
    d->at += h->d_reclen;
    if (!h->d_fileno) continue; /* deleted */
    size_t len = h->d_namlen;
    struct linux_dirent64* e = &d->entry;
    e->d_ino = h->d_fileno;
    e->d_off = ++d->index;
    e->d_type = h->d_type <= 12 ? h->d_type : 0; /* same numbers on both */
    e->d_reclen = (uint16_t)((offsetof(struct linux_dirent64, d_name) + len + 1 + 7) & ~7u);
    ps5_memcpy(e->d_name, h->d_name, len);
    e->d_name[len] = 0;
    return e;
  }
}
struct linux_dirent64* ps5_readdir(struct folder* d) { return ps5_readdir64(d); }
int ps5_closedir(struct folder* d) {
  if (!d) { g_errno = LINUX_EINVAL; return -1; }
  int r = ps5_close(d->fd);
  ps5_free(d->buf);
  ps5_free(d);
  return r;
}
