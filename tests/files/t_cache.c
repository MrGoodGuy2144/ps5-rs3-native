// SPDX-License-Identifier: GPL-3.0-or-later
/* The write cache against plain files: the same random calls on both, several threads, while another thread writes
 * out. In the end the file itself must be equal as well. */
#include <fcntl.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include "t.h"
int ps5_open64(const char*, int, ...); int ps5_close(int); int64_t ps5_read(int, void*, size_t); int64_t ps5_write(int, const void*, size_t);
int64_t ps5_lseek64(int, int64_t, int); int ps5_ftruncate64(int, int64_t); int ps5_fsync(int);
struct linux_stat; int ps5___xstat64(int, const char*, struct linux_stat*);
size_t cache_step(int64_t, int64_t);
static pthread_mutex_t count = PTHREAD_MUTEX_INITIALIZER;
#define T(c, ...) do { int ok_ = !!(c); pthread_mutex_lock(&count); CHECK(ok_, __VA_ARGS__); pthread_mutex_unlock(&count); } while (0)
static uint64_t next(uint64_t* x) { *x ^= *x << 13; *x ^= *x >> 7; *x ^= *x << 17; return *x; }
enum { MOST_SIZE = 3000000, MOST_IO = 200000 };
static char root[200];
static void* one(void* arg) {
  long id = (long)arg;
  uint64_t x = 88172645463325252ull + (uint64_t)id * 7919;
  char name[60], plain[300], host[300], *a = malloc(MOST_IO), *b = malloc(MOST_IO);
  struct stat st;
  snprintf(name, sizeof name, "/tmp/cache%ld", id);
  snprintf(host, sizeof host, "%s/tmp/cache%ld", root, id);
  snprintf(plain, sizeof plain, "%s/tmp/plain%ld", root, id);
  int f[2], g[2];
  for (int k = 0; k < 2; ++k) { f[k] = ps5_open64(name, k ? 02 : 01102, 0666); g[k] = open(plain, k ? O_RDWR : O_RDWR | O_CREAT | O_TRUNC, 0666); }
  T(f[0] >= 0 && f[1] >= 0 && g[0] >= 0 && g[1] >= 0);
  for (int i = 0; i < 12000; ++i) {
    int k = (int)(next(&x) & 1);
    unsigned what = next(&x) % 100;
    size_t n = next(&x) % 8 ? next(&x) % 9000 : next(&x) % MOST_IO;
    int64_t off = (int64_t)(next(&x) % MOST_SIZE), r, s;
    if (what < 40) {
      if (what < 30) { off &= ~4095ll; n = 4096; } /* as SQLite does */
      r = ps5_lseek64(f[k], off, 0); s = lseek(g[k], off, SEEK_SET); T(r == s);
    }
    if (what < 50) {
      for (size_t j = 0; j < n; j += 64) memcpy(a + j, &x, 8), next(&x);
      r = ps5_write(f[k], a, n); s = write(g[k], a, n); T(r == s, "%ld %ld", (long)r, (long)s);
    } else if (what < 92) {
      r = ps5_read(f[k], a, n); s = read(g[k], b, n); T(r == s && (r <= 0 || !memcmp(a, b, (size_t)r)), "read %ld %ld", (long)r, (long)s);
    } else if (what < 94) { r = ps5_ftruncate64(f[k], off); s = ftruncate(g[k], off); T(r == s); }
    else if (what < 96) { r = ps5_lseek64(f[k], 0, 2); s = lseek(g[k], 0, SEEK_END); T(r == s, "end %ld %ld", (long)r, (long)s); }
    else if (what < 98) { /* closed with data waiting, and opened again at once */
      int flag = next(&x) % 6 ? 0 : 01000;
      ps5_close(f[k]); close(g[k]); f[k] = ps5_open64(name, 02 | flag, 0666); g[k] = open(plain, O_RDWR | (flag ? O_TRUNC : 0)); T(f[k] >= 0 && g[k] >= 0);
    } else if (what < 99) { T(!ps5_fsync(f[k])); }
    else { int c = ps5_open64(name, 02001, 0), d = open(plain, O_WRONLY | O_APPEND); r = ps5_write(c, a, 777); s = write(d, a, 777); T(r == s); T(ps5_read(c, a, 1) == -1); ps5_close(c); close(d); }
  }
  for (int k = 0; k < 2; ++k) { ps5_close(f[k]); close(g[k]); }
  for (int i = 0; i < 2000 && cache_step(1ll << 40, INT64_MIN); ++i) usleep(1000);
  int c = open(host, O_RDONLY), d = open(plain, O_RDONLY);
  T(!fstat(c, &st)); int64_t size = st.st_size; T(!fstat(d, &st) && st.st_size == size, "sizes %ld %ld", (long)size, (long)st.st_size);
  for (ssize_t r; (r = read(c, a, 65536)) > 0;) T(read(d, b, 65536) == r && !memcmp(a, b, (size_t)r));
  close(c); close(d); unlink(host); unlink(plain); free(a); free(b);
  return NULL;
}
int main(void) {
  snprintf(root, sizeof root, "/tmp/rs3n-cache-%d", getpid());
  char p[300]; mkdir(root, 0700); snprintf(p, sizeof p, "%s/tmp", root); mkdir(p, 0700);
  files_set_root(root);
  pthread_t t[6];
  for (long i = 0; i < 6; ++i) pthread_create(&t[i], NULL, one, (void*)i);
  for (int i = 0; i < 6; ++i) pthread_join(t[i], NULL);
  rmdir(p); rmdir(root);
  return done("cache");
}
