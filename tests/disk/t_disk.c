// SPDX-License-Identifier: GPL-3.0-or-later
/* src/ps5/disk.c with 8 writing threads; run under the thread checker. */
#include "disk.h"
#include "core.h"
#include <assert.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
int core_log_file = -1;
/* The cache has its own test; here only when the writer asks for what. */
static int64_t since = -1; static int written;
size_t cache_step(int64_t now, int64_t age) {
  int64_t s = __atomic_load_n(&since, __ATOMIC_ACQUIRE);
  if (s < 0) return 0;
  if (age != INT64_MIN && now - s < age) return 65536;
  __atomic_store_n(&since, -1, __ATOMIC_RELEASE); __atomic_store_n(&written, 1, __ATOMIC_RELEASE);
  return 0;
}
static void change(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); __atomic_store_n(&written, 0, __ATOMIC_RELEASE); __atomic_store_n(&since, (int64_t)t.tv_sec * 1000000000 + t.tv_nsec, __ATOMIC_RELEASE); }
static int is_written(void) { return __atomic_load_n(&written, __ATOMIC_ACQUIRE); }
static char last[600];
void core_log(const char* f, ...) { va_list a; va_start(a, f); vsnprintf(last, sizeof last, f, a); va_end(a); puts(last); }
static void* work(void* a) {
  char p[300]; int id = (int)(long)a; snprintf(p, sizeof p, GUEST_DIR "/f%d", id);
  for (int r = 0; r < 20; ++r) {
    int fd = open(p, O_RDWR | O_CREAT | O_TRUNC, 0666); assert(fd >= 0); disk_opened(fd);
    char b[4096]; memset(b, 'a' + id, sizeof b);
    for (int i = 0; i < 200; ++i) { assert(disk_write(fd, b, sizeof b) == 4096); char l[40]; int n = snprintf(l, sizeof l, "t%d %d %d\n", id, r, i); disk_log(0, l, (size_t)n); }
    lseek(fd, 0, SEEK_SET); char c[4096]; long all = 0, k; while ((k = disk_read(fd, c, sizeof c)) > 0) { all += k; assert(c[0] == 'a' + id && c[k - 1] == 'a' + id); } assert(all == 200 * 4096);
    disk_closed(fd); close(fd);
  }
  return 0;
}
int main(void) {
  disk_start(); pthread_t t[8]; for (long i = 0; i < 8; ++i) pthread_create(&t[i], 0, work, (void*)i); for (int i = 0; i < 8; ++i) pthread_join(t[i], 0);
  int s[2]; assert(!pipe(s)); assert(disk_write(s[1], "x", 1) == 1); char c; assert(disk_read(s[0], &c, 1) == 1 && c == 'x');
  assert(disk_write(-1, "x", 1) == -1);
  disk_log_flush(); disk_report();
  FILE* f = fopen(GUEST_DIR "/driver.txt", "r"); int n = 0; char l[80]; while (fgets(l, sizeof l, f)) { int a, b, d; assert(sscanf(l, "t%d %d %d", &a, &b, &d) == 3); ++n; } printf("log lines %d of %d\n", n, 8 * 20 * 200); assert(n == 32000);
  usleep(500000); disk_report();
  change(); usleep(2000000); assert(!is_written()); /* may still change again */
  disk_hurry(1); usleep(300000); assert(is_written()); /* the menu opens */
  change(); usleep(300000); assert(is_written()); /* and as long as it is open */
  disk_hurry(0); usleep(200000); /* a step may be on its way */ change(); usleep(1000000); assert(!is_written());
  disk_finish(5); assert(is_written());
  puts("disk ok");
}
