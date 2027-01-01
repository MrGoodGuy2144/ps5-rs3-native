// SPDX-License-Identifier: GPL-3.0-or-later
/* RS3N_LATENCY=1: how long the processor waits for memory, before the client starts. Each read gives the place of the next.
 * "one line per 16 KB" reads few lines, which fit the caches, on many pages: slow there means small pages. */
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <time.h>
#include "core_internal.h"

static double chase(char* m, size_t size, size_t step) {
  const size_t n = size / step, reads = 1 << 20;
  uint32_t* order = ps5_malloc(n * sizeof *order);
  if (!order) return -1;
  uint64_t x = 88172645463325252ull;
  for (size_t i = 0; i < n; ++i) order[i] = (uint32_t)i;
  for (size_t i = n - 1; i; --i) { /* one round through all of them, in random order */
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    size_t k = x % i;
    uint32_t t = order[i]; order[i] = order[k]; order[k] = t;
  }
#define PLACE(i) (m + (i) * step + (step > 64 ? (i) * 64 % step : 0)) /* not always the same line of a page: those share a place in the cache */
  for (size_t i = 0; i < n; ++i) *(char**)PLACE(i) = PLACE((size_t)order[i]);
#undef PLACE
  ps5_free(order);
  char* at = m;
  struct timespec a, b;
  for (size_t i = 0; i < n && i < reads; ++i) at = *(char* volatile*)at;
  clock_gettime(CLOCK_MONOTONIC, &a);
  for (size_t i = 0; i < reads; ++i) at = *(char* volatile*)at;
  clock_gettime(CLOCK_MONOTONIC, &b);
  __asm__ volatile("" : : "r"(at));
  return ((double)(b.tv_sec - a.tv_sec) * 1e9 + (double)(b.tv_nsec - a.tv_nsec)) / (double)reads;
}
void core_latency(void) {
  const char* wish = core_getenv("RS3N_LATENCY");
  const size_t size = (size_t)64 << 20;
  if (!wish || *wish != '1') return;
  void* big = core_direct_map(size, 0, "a speed test");
  void* small = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  if (big) core_log("latency, heap memory: one line per 16 KB %.1f ns, all lines of 64 MB %.1f ns, of 2 MB %.1f ns, of 256 KB %.1f ns", chase(big, size, 16384), chase(big, size, 64), chase(big, 2 << 20, 64), chase(big, 256 << 10, 64));
  if (small != MAP_FAILED) core_log("latency, 16 KB pages: one line per 16 KB %.1f ns, all lines of 64 MB %.1f ns", chase(small, size, 16384), chase(small, size, 64));
  if (big) core_direct_unmap(big, size);
  if (small != MAP_FAILED) munmap(small, size);
}
