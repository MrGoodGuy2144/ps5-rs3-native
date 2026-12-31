// SPDX-License-Identifier: GPL-3.0-or-later
/* Descriptors, attributes, folders, paths, locks; the same calls on glibc and ours. */
#include "t.h"
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
int ps5_open64(const char*, int, ...), ps5___open64_2(const char*, int), ps5_close(int), ps5_fcntl64(int, int, ...), ps5_ioctl(int, uint64_t, ...), ps5_fsync(int), ps5_ftruncate64(int, long), ps5___xstat64(int, const char*, struct stat*), ps5___lxstat64(int, const char*, struct stat*), ps5___fxstat64(int, int, struct stat*), ps5_access(const char*, int), ps5_chmod(const char*, unsigned), ps5_fchmod(int, unsigned), ps5_fchown(int, unsigned, unsigned), ps5_utimes(const char*, const struct timeval*), ps5_unlink(const char*), ps5_rmdir(const char*), ps5_remove(const char*), ps5_rename(const char*, const char*), ps5_mkdir(const char*, unsigned), ps5_mkfifo(const char*, unsigned), ps5_mkstemp64(char*), ps5_closedir(void*);
ssize_t ps5_read(int, void*, size_t), ps5_write(int, const void*, size_t), ps5_readlink(const char*, char*, size_t);
long ps5_lseek64(int, long, int);
void* ps5_opendir(const char*);
struct dirent64* ps5_readdir64(void*);
char *ps5_getcwd(char*, size_t), *ps5_realpath(const char*, char*);

static char dir[] = "/tmp/files-fd-XXXXXX", p1[600], p2[600];
#define BOTH(what, a, b) do { errno = GERR = 0; long r1 = (long)(a); int e1 = errno; long r2 = (long)(b); CHECK(r1 == r2 && e1 == GERR, "%s: %ld errno %d, ours %ld errno %d", what, r1, e1, r2, GERR); } while (0)
#define FDS(what, a, b) do { errno = GERR = 0; int r1 = (a), e1 = errno, r2 = (b); CHECK((r1 < 0) == (r2 < 0) && e1 == GERR, "%s: %d errno %d, ours %d errno %d", what, r1, e1, r2, GERR); if (r1 >= 0) close(r1); if (r2 >= 0) ps5_close(r2); } while (0)
static const char* in(const char* sub) { snprintf(p1, sizeof p1, "%s/%s", dir, sub); return p1; }

static void same_stat(const char* p) {
  struct stat a, b;
  for (int l = 0; l < 2; ++l) {
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    errno = GERR = 0;
    int r1 = l ? lstat(p, &a) : stat(p, &a), r2 = l ? ps5___lxstat64(1, p, &b) : ps5___xstat64(1, p, &b);
    CHECK(r1 == r2 && errno == GERR, "stat %s: %d %d, ours %d %d", p, r1, errno, r2, GERR);
    CHECK((uint32_t)a.st_ino == b.st_ino && (uint32_t)a.st_dev == b.st_dev && a.st_mode == b.st_mode && a.st_nlink == b.st_nlink && a.st_uid == b.st_uid && a.st_gid == b.st_gid && a.st_size == b.st_size && a.st_blocks == b.st_blocks && a.st_blksize == b.st_blksize &&
      !memcmp(&a.st_mtim, &b.st_mtim, 16) && !memcmp(&a.st_atim, &b.st_atim, 16) && !memcmp(&a.st_ctim, &b.st_ctim, 16), "stat fields of %s", p);
  }
}

int main(void) {
  if (!mkdtemp(dir)) return 1;
  files_set_root(dir);
  char* p;
  umask(022);

  /* open: every combination of flags on every kind of target */
  static const int bits[] = {O_CREAT, O_EXCL, O_TRUNC, O_APPEND, O_NONBLOCK, O_DIRECTORY, O_NOFOLLOW, O_CLOEXEC, O_SYNC, O_NOCTTY};
  mkdir(in("folder"), 0755);
  if (symlink("target", in("link")) || symlink("nowhere", in("dangling"))) return 1;
  static const char* const targets[] = {"target", "missing", "folder", "link", "dangling", "folder/none/x", "target/x", ""};
  for (int m = 0; m < 1024 * 3; ++m) for (int t = 0; t < 8; ++t) {
    int fl = m % 3;
    for (int b = 0; b < 10; ++b) if (m / 3 >> b & 1) fl |= bits[b];
    if ((fl & O_CREAT) && (fl & O_DIRECTORY)) continue; /* differs between Linux versions */
    int r[2], e[2], got[2];
    for (int k = 0; k < 2; ++k) {
      close(open(in("target"), O_CREAT | O_WRONLY, 0644)); unlink(in("missing")); unlink(in("nowhere"));
      p = *targets[t] ? (char*)in(targets[t]) : "";
      errno = GERR = 0;
      r[k] = k ? ps5_open64(p, fl, 0640) : open(p, fl, 0640);
      e[k] = k ? GERR : errno;
      got[k] = r[k] < 0 ? 0 : k ? ps5_fcntl64(r[k], F_GETFL) | ps5_fcntl64(r[k], F_GETFD) << 28 : (fcntl(r[k], F_GETFL) & ~0100000) | fcntl(r[k], F_GETFD) << 28;
      if (r[k] >= 0) close(r[k]);
    }
    CHECK((r[0] < 0) == (r[1] < 0) && e[0] == e[1] && got[0] == got[1], "open(%s, %#o): %d errno %d flags %#o, ours %d errno %d flags %#o", targets[t], fl, r[0], e[0], got[0], r[1], e[1], got[1]);
  }
  unlink(in("missing")); unlink(in("nowhere"));

  /* reading, writing, position */
  int a = open(in("rw1"), O_RDWR | O_CREAT, 0644), b = ps5_open64(in("rw2"), O_RDWR | O_CREAT, 0644);
  BOTH("write", write(a, "0123456789", 10), ps5_write(b, "0123456789", 10));
  BOTH("lseek", lseek(a, -3, SEEK_END), ps5_lseek64(b, -3, SEEK_END));
  BOTH("lseek", lseek(a, -30, SEEK_END), ps5_lseek64(b, -30, SEEK_END));
  BOTH("lseek", lseek(a, 0, 9), ps5_lseek64(b, 0, 9));
  char x[5000] = {0}, y[5000] = {0};
  BOTH("read", read(a, x, 9), ps5_read(b, y, 9)); CHECK(!strcmp(x, y));
  BOTH("FIONREAD", ioctl(a, FIONREAD, x), ps5_ioctl(b, FIONREAD, y)); CHECK(*(int*)x == *(int*)y);
  lseek(a, 4, SEEK_SET); lseek(b, 4, SEEK_SET); BOTH("FIONREAD", ioctl(a, FIONREAD, x), ps5_ioctl(b, FIONREAD, y)); CHECK(*(int*)x == 6 && *(int*)y == 6);
  BOTH("ftruncate", ftruncate(a, 5), ps5_ftruncate64(b, 5)); BOTH("ftruncate", ftruncate(a, -5), ps5_ftruncate64(b, -5)); BOTH("fsync", fsync(a), ps5_fsync(b));
  BOTH("tty ioctl", ioctl(a, TCGETS, x), ps5_ioctl(b, TCGETS, y)); BOTH("FIOCLEX", ioctl(a, FIOCLEX), ps5_ioctl(b, FIOCLEX)); BOTH("GETFD", fcntl(a, F_GETFD), ps5_fcntl64(b, F_GETFD));
  int one = 1; BOTH("FIONBIO", ioctl(a, FIONBIO, &one), ps5_ioctl(b, FIONBIO, &one)); BOTH("GETFL", fcntl(a, F_GETFL) & ~0100000, ps5_fcntl64(b, F_GETFL));
  BOTH("SETFL", fcntl(a, F_SETFL, O_APPEND), ps5_fcntl64(b, F_SETFL, O_APPEND)); BOTH("GETFL", fcntl(a, F_GETFL) & ~0100000, ps5_fcntl64(b, F_GETFL));
  FDS("DUPFD", fcntl(a, F_DUPFD, 50), ps5_fcntl64(b, F_DUPFD, 50)); FDS("DUPFD_CLOEXEC", fcntl(a, F_DUPFD_CLOEXEC, 50), ps5_fcntl64(b, F_DUPFD_CLOEXEC, 50)); BOTH("DUPFD -1", fcntl(a, F_DUPFD, -1), ps5_fcntl64(b, F_DUPFD, -1));
  BOTH("command", fcntl(a, 9999), ps5_fcntl64(b, 9999)); BOTH("bad fd", fcntl(900, F_GETFL), ps5_fcntl64(900, F_GETFL)); BOTH("bad fd", read(900, x, 1), ps5_read(900, y, 1)); BOTH("bad fd", close(900), ps5_close(900)); BOTH("bad fd", ioctl(900, FIONREAD, x), ps5_ioctl(900, FIONREAD, y));

  /* locks as SQLite uses them: results and errors like the kernel's for one process */
  for (int i = 0; i < 20000; ++i) {
    struct flock64 l = {.l_type = (short)(rnd() % 4), .l_whence = (short)(rnd() % 4), .l_start = (long)(rnd() % 60) - 20, .l_len = (long)(rnd() % 60) - 20, .l_pid = 0}, m = l;
    int cmd = (int[]){F_GETLK, F_SETLK, F_SETLKW}[rnd() % 3], ro = rnd() % 4 == 0;
    int c = ro ? open(in("rw1"), O_RDONLY) : a, d = ro ? open(in("rw2"), O_RDONLY) : b;
    lseek(c, 7, SEEK_SET); lseek(d, 7, SEEK_SET);
    BOTH("lock", fcntl(c, cmd, &l), ps5_fcntl64(d, cmd, &m)); CHECK(!memcmp(&l, &m, sizeof l), "lock structure, command %d type %d/%d", cmd, l.l_type, m.l_type);
    if (ro) { close(c); close(d); }
  }
  close(a); ps5_close(b);
  BOTH("lock", fcntl(900, F_SETLK, &(struct flock64){0}), ps5_fcntl64(900, F_SETLK, &(struct flock64){0}));

  /* attributes and names */
  same_stat(in("rw1")); same_stat(in("folder")); same_stat(in("link")); same_stat(in("dangling")); same_stat(in("missing")); same_stat(in("target/x")); same_stat(dir);
  struct stat st; GERR = 0; CHECK(ps5___xstat64(7, dir, &st) == -1 && GERR == EINVAL);
  for (int m = 0; m < 9; ++m) BOTH("access", access(in("rw1"), m), ps5_access(p1, m));
  BOTH("access", access(in("missing"), 0), ps5_access(p1, 0));
  BOTH("chmod", chmod(in("rw1"), 0600), ps5_chmod(in("rw2"), 0600)); BOTH("chmod", chmod(in("missing"), 0600), ps5_chmod(p1, 0600)); stat(in("rw2"), &st); CHECK((st.st_mode & 07777) == 0600);
  a = open(in("rw2"), O_RDONLY); CHECK(!ps5_fchmod(a, 0640) && !fstat(a, &st) && (st.st_mode & 07777) == 0640); CHECK(!ps5_fchown(a, st.st_uid, -1u)); GERR = 0; CHECK(ps5_fchown(a, st.st_uid + 1, -1u) == -1 && GERR == EPERM); close(a);
  struct timeval tv[2] = {{1000, 5}, {2000, 6}}; CHECK(!ps5_utimes(in("rw2"), tv) && !stat(p1, &st) && st.st_atim.tv_sec == 1000 && st.st_mtim.tv_sec == 2000 && st.st_mtim.tv_nsec == 6000); CHECK(!ps5_utimes(p1, NULL));
  BOTH("mkdir", mkdir(in("m1"), 0750), ps5_mkdir(in("m2"), 0750)); BOTH("mkdir", mkdir(in("m1"), 0750), ps5_mkdir(in("m2"), 0750)); BOTH("mkdir", mkdir(in("no/m"), 0750), ps5_mkdir(p1, 0750));
  close(open(in("m1/f"), O_CREAT, 0600)); close(open(in("m2/f"), O_CREAT, 0600));
  BOTH("rmdir full", rmdir(in("m1")), ps5_rmdir(in("m2"))); BOTH("unlink folder", unlink(in("m1")), ps5_unlink(in("m2"))); BOTH("rmdir file", rmdir(in("m1/f")), ps5_rmdir(in("m2/f")));
  strcpy(p2, in("rw1")); BOTH("rename", rename(p2, in("m1/g")), 0); strcpy(p2, in("rw2")); CHECK(!ps5_rename(p2, in("m2/g")) && !access(in("m2/g"), 0)); BOTH("rename", rename(p2, in("x")), ps5_rename(p2, p1));
  BOTH("remove", remove(in("m1/f")), ps5_remove(in("m2/f"))); unlink(in("m1/g")); unlink(in("m2/g")); BOTH("remove", remove(in("m1")), ps5_remove(in("m2"))); BOTH("remove", remove(in("m1")), ps5_remove(in("m2")));
  GERR = 0; CHECK(ps5_mkfifo(in("pipe"), 0600) == -1 && GERR == EPERM);
  strcpy(p2, in("tmpXXXXXX")); a = ps5_mkstemp64(p2); CHECK(a >= 0 && !access(p2, 0) && !strstr(p2, "XXXXXX") && !fstat(a, &st) && (st.st_mode & 07777) == 0600); ps5_close(a); unlink(p2); strcpy(p2, "short"); GERR = 0; CHECK(ps5_mkstemp64(p2) == -1 && GERR == EINVAL);

  /* folders with many entries */
  mkdir(in("many"), 0755);
  for (int i = 0; i < 1500; ++i) { char n[100]; snprintf(n, sizeof n, "many/entry-%d-%.*s", i, i % 60, "abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyz"); if (i % 9) close(open(in(n), O_CREAT, 0600)); else mkdir(in(n), 0700); }
  DIR* d1 = opendir(in("many")); void* d2 = ps5_opendir(p1); int n = 0; struct dirent64* e1;
  while ((e1 = readdir64(d1))) { struct dirent64* e2 = ps5_readdir64(d2); CHECK(e2 && !strcmp(e1->d_name, e2->d_name) && e1->d_type == e2->d_type && e1->d_reclen == e2->d_reclen, "%s", e1->d_name); ++n; }
  GERR = 0; CHECK(n == 1502 && !ps5_readdir64(d2) && !GERR); closedir(d1); CHECK(!ps5_closedir(d2));
  BOTH("opendir", opendir(in("missing")), ps5_opendir(p1)); BOTH("opendir", opendir(in("target")), ps5_opendir(p1));

  /* paths */
  char home[300], out[1024], want[1100]; snprintf(home, sizeof home, "%s/home", dir); mkdir(home, 0755);
  CHECK(!strcmp(ps5_getcwd(x, sizeof x), home)); GERR = 0; CHECK(!ps5_getcwd(x, 3) && GERR == ERANGE); p = ps5_getcwd(NULL, 0); CHECK(!strcmp(p, home)); free(p);
  static const char* const maps[][2] = {{"/etc/os-release", "/root/etc/os-release"}, {"/tmp/x", "/tmp/x"}, {"/var/tmp/a/../b", "/tmp/b"}, {"/dev/shm/s", "/tmp/s"}, {"/tmpfile", "/root/tmpfile"}, {"//usr///lib/./x/", "/root/usr/lib/x/"}, {"/etc/../../etc/a", "/root/etc/a"}, {"/proc/cpuinfo", "/root/proc/cpuinfo"}, {"file", "/home/file"}, {"/home/user/x", "/root/home/user/x"}};
  char other[64]; int logs; extern int files_test_logs;
  for (size_t i = 0; i < sizeof maps / sizeof *maps; ++i) { snprintf(want, sizeof want, "%s%s", dir, maps[i][1]); const char* r = files_host_path(maps[i][0], out); CHECK(r && !strcmp(r, want), "%s -> %s", maps[i][0], r); }
  logs = files_test_logs; files_host_path("/opt/new", out); files_host_path("/opt/new", out); CHECK(files_test_logs == logs + 1, "each path is logged once");
  snprintf(other, sizeof other, "%s-other/x", dir); snprintf(want, sizeof want, "%s/tmp%s-other/x", dir, dir + 4); CHECK(!strcmp(files_host_path(other, out), want), "a folder that only starts like the root: %s", out);
  memset(x, 'a', 2000); x[0] = '/'; x[2000] = 0; GERR = 0; CHECK(!files_host_path(x, out) && GERR == ENAMETOOLONG); GERR = 0; CHECK(!files_host_path("", out) && GERR == ENOENT);
  CHECK(!strcmp(files_host_path("/proc/self/exe", out), "/data/rs3-native/client/prog") && ps5_readlink("/proc/self/exe", x, sizeof x) == 28 && !memcmp(x, "/data/rs3-native/client/prog", 28));
  CHECK(ps5_readlink("/proc/self/exe", x, 4) == 4); BOTH("readlink", readlink(in("target"), x, 9), ps5_readlink(p1, y, 9)); BOTH("readlink", readlink(in("missing"), x, 9), ps5_readlink(p1, y, 9));
  static const char* const reals[] = {"folder", "folder/", "folder/../target", "folder/.", "missing", "target/", "target/..", "missing/..", "folder//..//folder"};
  for (int i = 0; i < 9; ++i) { in(reals[i]); errno = GERR = 0; char *r1 = realpath(p1, NULL), *r2 = ps5_realpath(p1, NULL); CHECK(!r1 == !r2 && (r1 || errno == GERR) && (!r1 || !strcmp(r1, r2)), "realpath %s: %s %d, ours %s %d", reals[i], r1, errno, r2, GERR); free(r1); free(r2); }
  a = ps5_open64("/etc/machine-id", O_RDONLY); CHECK(a >= 0 && ps5_read(a, x, 100) == 33 && x[32] == '\n'); ps5_close(a); a = ps5_open64("/etc/machine-id", O_RDONLY); CHECK(ps5_read(a, y, 100) == 33 && !memcmp(x, y, 33)); ps5_close(a);

  /* devices */
  a = ps5_open64("/dev/urandom", O_RDONLY); memset(x, 0, 1000); CHECK(ps5_read(a, x, 1000) == 1000 && memcmp(x, x + 500, 500) && ps5_read(a, y, 1000) == 1000 && memcmp(x, y, 1000));
  b = ps5_fcntl64(a, F_DUPFD, 0); ps5_close(a); CHECK(ps5_read(b, y, 16) == 16 && memcmp(x, y, 16)); struct stat s2; CHECK(!ps5___fxstat64(1, b, &s2) && !stat("/dev/urandom", &st) && s2.st_mode == st.st_mode && s2.st_rdev == st.st_rdev); ps5_close(b);
  a = ps5_open64("/dev/null", O_RDWR); CHECK(ps5_write(a, x, 77) == 77 && ps5_read(a, x, 77) == 0); ps5_close(a); a = ps5_open64("/dev/zero", O_RDONLY); CHECK(ps5_read(a, x, 77) == 77 && !x[0] && !x[76]); ps5_close(a);
  a = ps5_open64(in("target"), O_RDWR | O_TRUNC); CHECK(ps5_write(a, "x", 1) == 1 && ps5_lseek64(a, 0, SEEK_SET) == 0 && ps5_read(a, x, 9) == 1, "a reused number is no device"); ps5_close(a);
  char cmd[400]; snprintf(cmd, sizeof cmd, "rm -r '%s'", dir); if (system(cmd)) return 1;
  return done("descriptors");
}
