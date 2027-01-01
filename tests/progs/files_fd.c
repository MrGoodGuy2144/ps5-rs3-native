/* Files area on the console: descriptors, attributes, folders, locks as SQLite uses them.
 * One line per check; the text must be the same as on the PC. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
static int bad;
#define T(name, c) do { errno = 0; int ok_ = !!(c); printf("%s %s", ok_ ? "PASS" : "FAIL", name); if (!ok_) { ++bad; printf(" (line %d, errno %d)", __LINE__, errno); } puts(""); } while (0)
#define FAILS(name, c, e) do { errno = 0; long r_ = (long)(c); int e_ = errno, ok_ = r_ == -1 && e_ == (e); printf("%s %s", ok_ ? "PASS" : "FAIL", name); if (!ok_) { ++bad; printf(" (result %ld, errno %d, wanted %d)", r_, e_, e); } puts(""); } while (0)
static char dir[64] = "/tmp/files-XXXXXX", buf[300];
static const char* in(const char* n) { static char p[4][200]; static int i; i = (i + 1) & 3; snprintf(p[i], 200, "%s/%s", dir, n); return p[i]; }
static int lock(int fd, int cmd, int type, long start, long len) { struct flock64 l = {.l_type = type, .l_whence = SEEK_SET, .l_start = start, .l_len = len}; int r = fcntl(fd, cmd, &l); return r ? r : cmd == F_GETLK ? l.l_type : 0; }

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  struct stat64 st, s2;
  int a = mkstemp64(dir);
  T("mkstemp", a >= 0 && !strstr(dir, "XXXXXX")); close(a); unlink(dir);
  T("mkdir", !mkdir(dir, 0755));
  FAILS("mkdir again", mkdir(dir, 0755), EEXIST);
  T("open, create", (a = open(in("f"), O_RDWR | O_CREAT | O_EXCL, 0640)) >= 0);
  FAILS("open, O_EXCL", open(in("f"), O_RDWR | O_CREAT | O_EXCL, 0640), EEXIST);
  FAILS("open, missing", open(in("no"), O_RDONLY), ENOENT);
  FAILS("open, file as a folder", open(in("f/x"), O_RDONLY), ENOTDIR);
  FAILS("open, O_DIRECTORY on a file", open(in("f"), O_RDONLY | O_DIRECTORY), ENOTDIR);
  FAILS("open, folder for writing", open(dir, O_RDWR), EISDIR);
  T("write", write(a, "0123456789", 10) == 10);
  T("lseek", lseek64(a, -4, SEEK_END) == 6 && read(a, buf, 99) == 4 && !memcmp(buf, "6789", 4));
  FAILS("lseek before the start", lseek64(a, -40, SEEK_END), EINVAL);
  T("lseek far behind the end", lseek64(a, 5000000000l, SEEK_SET) == 5000000000l && lseek64(a, 0, SEEK_SET) == 0);
  int n = -1; T("FIONREAD", !ioctl(a, FIONREAD, &n) && n == 10);
  T("fstat", !fstat64(a, &st) && st.st_size == 10 && S_ISREG(st.st_mode) && st.st_nlink == 1);
  T("fstat, mode", (st.st_mode & 0600) == 0600);
  T("stat", !stat64(in("f"), &s2) && s2.st_ino == st.st_ino && s2.st_dev == st.st_dev && s2.st_size == 10);
  FAILS("stat, missing", stat64(in("no"), &s2), ENOENT);
  T("stat, folder", !stat64(dir, &s2) && S_ISDIR(s2.st_mode));
  T("ftruncate", !ftruncate64(a, 4) && !fstat64(a, &st) && st.st_size == 4 && !ftruncate64(a, 100000) && !fstat64(a, &st) && st.st_size == 100000);
  buf[0] = 1; T("a grown file is zero", lseek64(a, 99999, SEEK_SET) == 99999 && read(a, buf, 5) == 1 && !buf[0]);
  T("fsync", !fsync(a));
  T("fchmod", !fchmod(a, 0600));
  struct timeval tv[2] = {{1000000000, 0}, {1100000000, 0}};
  T("utimes", !utimes(in("f"), tv) && !stat64(in("f"), &s2) && s2.st_mtim.tv_sec == 1100000000);
  T("access", !access(in("f"), R_OK | W_OK));
  FAILS("access, missing", access(in("no"), F_OK), ENOENT);
  T("F_GETFL", (fcntl(a, F_GETFL) & (O_ACCMODE | O_APPEND | O_NONBLOCK)) == O_RDWR);
  T("F_SETFL O_APPEND", !fcntl(a, F_SETFL, O_APPEND) && lseek64(a, 0, SEEK_SET) == 0 && write(a, "end", 3) == 3 && !fstat64(a, &st) && st.st_size == 100003);
  T("FD_CLOEXEC", !fcntl(a, F_SETFD, FD_CLOEXEC) && fcntl(a, F_GETFD) == FD_CLOEXEC);
#ifndef CONSOLE /* apps may not duplicate descriptors there; the client does not */
  int d = fcntl(a, F_DUPFD_CLOEXEC, 30); T("F_DUPFD_CLOEXEC", d >= 30 && lseek64(a, 7, SEEK_SET) == 7 && lseek64(d, 0, SEEK_CUR) == 7); close(d);
#else
  int d = 999;
#endif
  FAILS("closed descriptor", read(d, buf, 1), EBADF);
  FAILS("ioctl of a terminal", ioctl(a, 0x5401 /* TCGETS */, buf), ENOTTY);

  /* SQLite: PENDING at 1 GiB, RESERVED behind it, SHARED 510 bytes; two connections, one process */
  long P = 0x40000000; int b = open(in("f"), O_RDWR);
  T("lock, shared", !lock(a, F_SETLK, F_RDLCK, P, 1) && !lock(a, F_SETLK, F_RDLCK, P + 2, 510) && !lock(a, F_SETLK, F_UNLCK, P, 1));
  T("lock, reserved", !lock(a, F_SETLK, F_WRLCK, P + 1, 1));
  T("lock, seen as free by the same process", lock(b, F_GETLK, F_WRLCK, P + 1, 1) == F_UNLCK);
  T("lock, exclusive", !lock(a, F_SETLK, F_WRLCK, P, 1) && !lock(a, F_SETLK, F_WRLCK, P + 2, 510));
  T("lock, back to shared", !lock(a, F_SETLK, F_RDLCK, P + 2, 510) && !lock(a, F_SETLK, F_UNLCK, P, 2));
  T("lock, waiting", !lock(b, F_SETLKW, F_WRLCK, 0, 0));
  T("lock, unlock all", !lock(a, F_SETLK, F_UNLCK, 0, 0)); close(b);
  b = open(in("f"), O_RDONLY); FAILS("lock, write lock on a read-only file", lock(b, F_SETLK, F_WRLCK, 0, 1), EBADF); close(b);
  FAILS("lock, closed descriptor", lock(b, F_SETLK, F_WRLCK, 0, 1), EBADF);
  close(a);

  T("rename", !rename(in("f"), in("g")) && access(in("f"), F_OK) == -1 && !access(in("g"), F_OK));
  close(open(in("h"), O_CREAT | O_WRONLY, 0600)); T("rename over a file", !rename(in("g"), in("h")) && !stat64(in("h"), &st) && st.st_size == 100003);
  FAILS("rename, missing", rename(in("no"), in("x")), ENOENT);
  FAILS("rmdir, not empty", rmdir(dir), ENOTEMPTY);
  FAILS("rmdir, file", rmdir(in("h")), ENOTDIR);
  FAILS("unlink, folder", unlink(dir), EISDIR);
  for (int i = 0; i < 300; ++i) { snprintf(buf, sizeof buf, "entry-with-a-longer-name-%d", i); close(open(in(buf), O_CREAT | O_WRONLY, 0600)); }
  mkdir(in("sub"), 0755);
  DIR* o = opendir(dir); int files = 0, dirs = 0, dots = 0; struct dirent64* e;
  while (o && (e = readdir64(o))) { if (*e->d_name == '.') ++dots; else if (e->d_type == DT_DIR) ++dirs; else if (e->d_type == DT_REG) ++files; if (*e->d_name != '.') remove(in(e->d_name)); }
  T("readdir", o && files == 301 && dirs == 1 && dots == 2); if (o) closedir(o);
  FAILS("opendir, missing", opendir(in("no")) ? 0 : -1, ENOENT);
  o = opendir(dir); n = 0; while (o && (e = readdir64(o))) if (*e->d_name != '.') { ++n; remove(in(e->d_name)); } if (o) closedir(o);
  T("removed while reading", n < 200);
  char real[4096], want[200]; snprintf(buf, sizeof buf, "%s/../%s/./", dir, dir + 5);
  T("realpath", realpath(buf, real) && realpath(dir, want + 0) && !strcmp(real, want));
  T("getcwd", getcwd(real, sizeof real) && *real == '/');
  T("relative path", (a = open("files-relative", O_CREAT | O_RDWR, 0600)) >= 0 && !close(a) && !unlink("files-relative"));
  T("rmdir", !rmdir(dir)); FAILS("rmdir, missing", rmdir(dir), ENOENT);

  a = open("/dev/urandom", O_RDONLY); char r1[64] = {0}, r2[64] = {0};
  T("/dev/urandom", read(a, r1, 64) == 64 && read(a, r2, 64) == 64 && memcmp(r1, r2, 64)); T("/dev/urandom, stat", !fstat64(a, &st) && S_ISCHR(st.st_mode)); close(a);
  a = open("/dev/null", O_RDWR); T("/dev/null", write(a, "x", 1) == 1 && read(a, buf, 9) == 0); close(a);
  T("/proc/self/exe", readlink("/proc/self/exe", real, sizeof real) > 1 && *real == '/');
  printf("%d failed\n", bad);
  return bad != 0;
}
