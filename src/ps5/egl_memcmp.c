// SPDX-License-Identifier: GPL-3.0-or-later
/* Blocks of 32, 16, 8 and 4 bytes; the last block overlaps the one before, so nothing past the end is read. */
#include <immintrin.h>
#include <stdint.h>
#include <string.h>
#include "egl_memcmp.h"

static inline uint64_t load8(const uint8_t* p) { uint64_t v; __builtin_memcpy(&v, p, 8); return v; }
static inline uint32_t load4(const uint8_t* p) { uint32_t v; __builtin_memcpy(&v, p, 4); return v; }
static inline int differ(const uint8_t* a, const uint8_t* b, unsigned at) { return (int)a[at] - (int)b[at]; }
static inline int order8(uint64_t x, uint64_t y) { return __builtin_bswap64(x) < __builtin_bswap64(y) ? -1 : 1; }

__attribute__((target("avx2"))) int gldrv_memcmp(const void* first, const void* second, size_t n) {
  const uint8_t *a = first, *b = second;
  if (n >= 32) {
    for (size_t at = 0;; at = at + 64 <= n ? at + 32 : n - 32) {
      unsigned same = (unsigned)_mm256_movemask_epi8(_mm256_cmpeq_epi8(_mm256_loadu_si256((const __m256i*)(a + at)), _mm256_loadu_si256((const __m256i*)(b + at))));
      if (same != ~0u) return differ(a + at, b + at, (unsigned)__builtin_ctz(~same));
      if (at + 32 == n) return 0;
    }
  }
  if (n >= 16) {
    for (size_t at = 0;; at = n - 16) {
      unsigned same = (unsigned)_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_loadu_si128((const __m128i*)(a + at)), _mm_loadu_si128((const __m128i*)(b + at))));
      if (same != 0xffff) return differ(a + at, b + at, (unsigned)__builtin_ctz(~same));
      if (at + 16 == n) return 0;
    }
  }
  if (n >= 8) {
    uint64_t x = load8(a), y = load8(b);
    if (x != y) return order8(x, y);
    x = load8(a + n - 8);
    y = load8(b + n - 8);
    return x == y ? 0 : order8(x, y);
  }
  if (n >= 4) {
    uint64_t x = (uint64_t)load4(a) | (uint64_t)load4(a + n - 4) << 32, y = (uint64_t)load4(b) | (uint64_t)load4(b + n - 4) << 32;
    return x == y ? 0 : order8(x, y);
  }
  for (size_t at = 0; at < n; ++at) if (a[at] != b[at]) return differ(a, b, (unsigned)at);
  return 0;
}
