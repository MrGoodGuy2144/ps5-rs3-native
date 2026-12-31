// SPDX-License-Identifier: GPL-3.0-or-later
/* Memory and string functions that are called millions of times, with AVX2 (the
 * console's CPU has it). Reads never cross into a 4 KB page that the caller's
 * data does not touch. */
#include <immintrin.h>
#include "files_internal.h"
#define FAST __attribute__((target("avx2,bmi"), no_builtin))
typedef __m256i v32;
typedef __m128i v16;
#define LOAD(p) _mm256_loadu_si256((const v32*)(p))
#define STORE(p, v) _mm256_storeu_si256((v32*)(p), (v))
#define LOAD16(p) _mm_loadu_si128((const v16*)(p))
#define STORE16(p, v) _mm_storeu_si128((v16*)(p), (v))
#define EQMASK(a, b) ((uint32_t)_mm256_movemask_epi8(_mm256_cmpeq_epi8((a), (b))))
typedef uint64_t __attribute__((aligned(1), may_alias)) u64u;
typedef uint32_t __attribute__((aligned(1), may_alias)) u32u;
typedef uint16_t __attribute__((aligned(1), may_alias)) u16u;

/* All loads of a small case come before its stores, so overlap is harmless. */
FAST void* ps5_memmove(void* dst, const void* src, size_t n) {
  uint8_t* d = dst;
  const uint8_t* s = src;
  if (n <= 16) {
    if (n >= 8) { uint64_t a = *(const u64u*)s, b = *(const u64u*)(s + n - 8); *(u64u*)d = a; *(u64u*)(d + n - 8) = b; }
    else if (n >= 4) { uint32_t a = *(const u32u*)s, b = *(const u32u*)(s + n - 4); *(u32u*)d = a; *(u32u*)(d + n - 4) = b; }
    else if (n >= 2) { uint16_t a = *(const u16u*)s, b = *(const u16u*)(s + n - 2); *(u16u*)d = a; *(u16u*)(d + n - 2) = b; }
    else if (n) *d = *s;
    return dst;
  }
  if (n <= 32) { v16 a = LOAD16(s), b = LOAD16(s + n - 16); STORE16(d, a); STORE16(d + n - 16, b); return dst; }
  if (n <= 64) { v32 a = LOAD(s), b = LOAD(s + n - 32); STORE(d, a); STORE(d + n - 32, b); return dst; }
  if (n <= 128) {
    v32 a = LOAD(s), b = LOAD(s + 32), c = LOAD(s + n - 64), e = LOAD(s + n - 32);
    STORE(d, a); STORE(d + 32, b); STORE(d + n - 64, c); STORE(d + n - 32, e);
    return dst;
  }
  if ((uintptr_t)d - (uintptr_t)s >= n) { /* forward is safe */
    v32 head = LOAD(s), t0 = LOAD(s + n - 128), t1 = LOAD(s + n - 96), t2 = LOAD(s + n - 64), t3 = LOAD(s + n - 32);
    uint8_t* end = d + n;
    size_t skip = 32 - ((uintptr_t)d & 31);
    uint8_t* p = d + skip;
    s += skip;
    size_t left = n - skip;
    if (left > 128) {
      v32 a = LOAD(s), b = LOAD(s + 32), c = LOAD(s + 64), e = LOAD(s + 96);
      STORE(d, head); /* after the first loads: d may be just below s */
      for (;;) {
        _mm256_store_si256((v32*)p, a); _mm256_store_si256((v32*)(p + 32), b);
        _mm256_store_si256((v32*)(p + 64), c); _mm256_store_si256((v32*)(p + 96), e);
        p += 128; s += 128; left -= 128;
        if (left <= 128) break;
        a = LOAD(s); b = LOAD(s + 32); c = LOAD(s + 64); e = LOAD(s + 96);
      }
    } else STORE(d, head);
    STORE(end - 128, t0); STORE(end - 96, t1); STORE(end - 64, t2); STORE(end - 32, t3);
    return dst;
  }
  /* d lies inside s..s+n: backward */
  v32 h0 = LOAD(s), h1 = LOAD(s + 32), h2 = LOAD(s + 64), h3 = LOAD(s + 96), tail = LOAD(s + n - 32);
  size_t skip = (uintptr_t)(d + n) & 31;
  if (!skip) skip = 32;
  size_t left = n - skip;
  int first = 1;
  while (left > 128) {
    v32 a = LOAD(s + left - 32), b = LOAD(s + left - 64), c = LOAD(s + left - 96), e = LOAD(s + left - 128);
    if (first) { STORE(d + n - 32, tail); first = 0; }
    _mm256_store_si256((v32*)(d + left - 32), a); _mm256_store_si256((v32*)(d + left - 64), b);
    _mm256_store_si256((v32*)(d + left - 96), c); _mm256_store_si256((v32*)(d + left - 128), e);
    left -= 128;
  }
  if (first) STORE(d + n - 32, tail);
  STORE(d + 96, h3); STORE(d + 64, h2); STORE(d + 32, h1); STORE(d, h0);
  return dst;
}
FAST void* ps5_memcpy(void* restrict d, const void* restrict s, size_t n) { return ps5_memmove(d, s, n); }

FAST void* ps5_memset(void* dst, int c, size_t n) {
  uint8_t* d = dst;
  uint64_t w = 0x0101010101010101ull * (uint8_t)c;
  if (n <= 16) {
    if (n >= 8) { *(u64u*)d = w; *(u64u*)(d + n - 8) = w; }
    else if (n >= 4) { *(u32u*)d = (uint32_t)w; *(u32u*)(d + n - 4) = (uint32_t)w; }
    else if (n >= 2) { *(u16u*)d = (uint16_t)w; *(u16u*)(d + n - 2) = (uint16_t)w; }
    else if (n) *d = (uint8_t)c;
    return dst;
  }
  v32 v = _mm256_set1_epi8((char)c);
  if (n <= 32) { STORE16(d, _mm256_castsi256_si128(v)); STORE16(d + n - 16, _mm256_castsi256_si128(v)); return dst; }
  STORE(d, v); STORE(d + n - 32, v);
  if (n <= 64) return dst;
  uint8_t* end = d + n;
  uint8_t* p = (uint8_t*)(((uintptr_t)d + 32) & ~(uintptr_t)31);
  for (; p + 128 <= end; p += 128) {
    _mm256_store_si256((v32*)p, v); _mm256_store_si256((v32*)(p + 32), v);
    _mm256_store_si256((v32*)(p + 64), v); _mm256_store_si256((v32*)(p + 96), v);
  }
  for (; p + 32 <= end; p += 32) _mm256_store_si256((v32*)p, v);
  return dst;
}

FAST int ps5_memcmp(const void* pa, const void* pb, size_t n) {
  const uint8_t *a = pa, *b = pb;
  if (n >= 32) {
    size_t i = 0;
    for (;;) {
      uint32_t m = ~EQMASK(LOAD(a + i), LOAD(b + i));
      if (m) { i += _tzcnt_u32(m); return a[i] - b[i]; }
      i += 32;
      if (i == n) return 0;
      if (i > n - 32) i = n - 32;
    }
  }
  if (n >= 16) {
    uint32_t m = 0xffff & ~(uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(LOAD16(a), LOAD16(b)));
    if (!m) { a += n - 16; b += n - 16; m = 0xffff & ~(uint32_t)_mm_movemask_epi8(_mm_cmpeq_epi8(LOAD16(a), LOAD16(b))); }
    if (!m) return 0;
    m = _tzcnt_u32(m);
    return a[m] - b[m];
  }
  if (n >= 8) {
    uint64_t x = *(const u64u*)a, y = *(const u64u*)b;
    if (x == y) { x = *(const u64u*)(a + n - 8); y = *(const u64u*)(b + n - 8); }
    if (x == y) return 0;
    return __builtin_bswap64(x) < __builtin_bswap64(y) ? -1 : 1;
  }
  for (size_t i = 0; i < n; ++i) if (a[i] != b[i]) return a[i] - b[i];
  return 0;
}

/* Aligned loads: they never cross a page. */
FAST size_t ps5_strlen(const char* s) {
  const v32 zero = _mm256_setzero_si256();
  const char* p = (const char*)((uintptr_t)s & ~(uintptr_t)31);
  uint32_t m = EQMASK(_mm256_load_si256((const v32*)p), zero) >> ((uintptr_t)s & 31);
  if (m) return _tzcnt_u32(m);
  for (;;) {
    p += 32;
    m = EQMASK(_mm256_load_si256((const v32*)p), zero);
    if (m) return (size_t)(p - s) + _tzcnt_u32(m);
  }
}
FAST void* ps5_memchr(const void* start, int c, size_t n) {
  if (!n) return NULL;
  const v32 want = _mm256_set1_epi8((char)c);
  const uint8_t* s = start;
  const uint8_t* p = (const uint8_t*)((uintptr_t)s & ~(uintptr_t)31);
  size_t seen = (size_t)(32 - (s - p)); /* bytes of s covered by the block at p */
  uint32_t m = EQMASK(_mm256_load_si256((const v32*)p), want) >> (s - p);
  if (m) { unsigned i = _tzcnt_u32(m); return i < n ? (void*)(s + i) : NULL; }
  while (seen < n) {
    p += 32;
    m = EQMASK(_mm256_load_si256((const v32*)p), want);
    if (m) { size_t i = seen + _tzcnt_u32(m); return i < n ? (void*)(s + i) : NULL; }
    seen += 32;
  }
  return NULL;
}
FAST char* ps5_strchr(const char* s, int c) {
  const v32 want = _mm256_set1_epi8((char)c), zero = _mm256_setzero_si256();
  const char* p = (const char*)((uintptr_t)s & ~(uintptr_t)31);
  v32 v = _mm256_load_si256((const v32*)p);
  uint32_t m = (EQMASK(v, want) | EQMASK(v, zero)) >> (s - p);
  if (m) p = s;
  while (!m) {
    p += 32;
    v = _mm256_load_si256((const v32*)p);
    m = EQMASK(v, want) | EQMASK(v, zero);
  }
  p += _tzcnt_u32(m);
  return *p == (char)c ? (char*)p : NULL;
}

/* Common part of strcmp and strncmp. */
static inline FAST int compare(const uint8_t* a, const uint8_t* b, size_t n) {
  const v32 zero = _mm256_setzero_si256();
  size_t i = 0;
  while (i < n) {
    if (((uintptr_t)(a + i) & 4095) <= 4096 - 32 && ((uintptr_t)(b + i) & 4095) <= 4096 - 32) {
      v32 x = LOAD(a + i);
      uint32_t m = ~EQMASK(x, LOAD(b + i)) | EQMASK(x, zero);
      if (!m) { i += 32; continue; }
      i += _tzcnt_u32(m);
      return i < n ? a[i] - b[i] : 0;
    }
    for (int k = 0; k < 32 && i < n; ++k, ++i) if (a[i] != b[i] || !a[i]) return a[i] - b[i];
  }
  return 0;
}
FAST int ps5_strcmp(const char* a, const char* b) { return compare((const uint8_t*)a, (const uint8_t*)b, SIZE_MAX); }
FAST int ps5_strncmp(const char* a, const char* b, size_t n) { return compare((const uint8_t*)a, (const uint8_t*)b, n); }
