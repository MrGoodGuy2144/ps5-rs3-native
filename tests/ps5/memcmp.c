// SPDX-License-Identifier: GPL-3.0-or-later
/* The graphics driver's memcmp against the C library's, for every length up to 300, every place of a difference, and with
 * both blocks ending right before a page that cannot be read.
 * sources: src/ps5/egl_memcmp.c */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "egl_memcmp.h"
static int sign(int v) { return (v > 0) - (v < 0); }
static uint8_t* before_a_wall(void) {
  uint8_t* p = mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED || mprotect(p + 4096, 4096, PROT_NONE)) exit(2);
  return p + 4096;
}
int main(void) {
  uint8_t *ea = before_a_wall(), *eb = before_a_wall();
  int (*volatile reference)(const void*, const void*, size_t) = memcmp;
  unsigned long checks = 0;
  srand(1);
  for (size_t n = 0; n <= 300; ++n) for (size_t shift = 0; shift < 3; ++shift) {
    uint8_t *a = ea - n - shift, *b = eb - n;
    for (size_t i = 0; i < n; ++i) a[i] = b[i] = (uint8_t)rand();
    if (gldrv_memcmp(a, b, n)) { printf("FAIL memcmp: equal blocks of %zu\n", n); return 1; }
    for (size_t at = 0; at < n; ++at) {
      uint8_t kept = b[at], last = b[n - 1];
      b[at] ^= (uint8_t)(1 + rand() % 255);
      if (at + 1 < n && rand() % 2) b[n - 1] ^= 0x80; /* a second one, further on, must not count */
      if (sign(gldrv_memcmp(a, b, n)) != sign(reference(a, b, n))) { printf("FAIL memcmp: %zu bytes, difference at %zu\n", n, at); return 1; }
      ++checks;
      b[n - 1] = last;
      b[at] = kept;
    }
  }
  printf("ok   memcmp of the graphics driver (%lu differences)\n", checks);
  return 0;
}
