// SPDX-License-Identifier: GPL-3.0-or-later
/* libm functions for which glibc sets errno, and zlib's start functions. */
#include "files_internal.h"
#include <math.h>
#include <zlib.h>
void sincos(double, double*, double*); /* the console has them, the SDK's math.h does not */
void sincosf(float, float*, float*);

/* ---- libm: the console's function, then glibc's errno ----
 * EDOM: the result is NaN although no argument is. ERANGE: too large, or a pole. */
#define ONE(name, T, limits) T G(name)(T x) { \
  T r = name(x); \
  if (__builtin_expect(!isfinite(r), 0) && !isnan(x)) { \
    if (isnan(r)) g_errno = LINUX_EDOM; else if (limits && isfinite(x)) g_errno = LINUX_ERANGE; \
  } \
  return r; }
ONE(acos, double, 0) ONE(acosf, float, 0) ONE(asin, double, 0) ONE(asinf, float, 0)
ONE(sin, double, 0) ONE(sinf, float, 0) ONE(cos, double, 0) ONE(cosf, float, 0) ONE(tan, double, 1) ONE(tanf, float, 1)
ONE(log, double, 1) ONE(logf, float, 1) ONE(log2, double, 1) ONE(log10, double, 1)
#define EXP(name, T) T G(name)(T x) { \
  T r = name(x); \
  if (__builtin_expect(!isfinite(r) || r == 0, 0) && isfinite(x)) g_errno = LINUX_ERANGE; \
  return r; }
EXP(exp, double) EXP(expf, float)
#define TWO(name, T, underflow) T G(name)(T x, T y) { \
  T r = name(x, y); \
  if (__builtin_expect(!isfinite(r), 0)) { \
    if (isnan(r)) { if (!isnan(x) && !isnan(y)) g_errno = LINUX_EDOM; } \
    else if (isfinite(x) && isfinite(y)) g_errno = LINUX_ERANGE; \
  } else if (underflow && r == 0 && x != 0 && isfinite(x) && isfinite(y)) g_errno = LINUX_ERANGE; \
  return r; }
TWO(pow, double, 1) TWO(powf, float, 1) TWO(fmod, double, 0) TWO(fmodf, float, 0)
float G(ldexpf)(float x, int n) {
  float r = ldexpf(x, n);
  if (isfinite(x) && x != 0 && (!isfinite(r) || r == 0)) g_errno = LINUX_ERANGE;
  return r;
}
void G(sincos)(double x, double* s, double* c) { sincos(x, s, c); if (isinf(x)) g_errno = LINUX_EDOM; }
void G(sincosf)(float x, float* s, float* c) { sincosf(x, s, c); if (isinf(x)) g_errno = LINUX_EDOM; }
/* one instruction; a library function may compute it in many steps */
__attribute__((target("fma"))) float G(fmaf)(float a, float b, float c) { return __builtin_fmaf(a, b, c); }

/* ---- zlib: 40 KB per stream from the program's heap, not from the console's small one ---- */
_Static_assert(sizeof(z_stream) == 112 && offsetof(z_stream, zalloc) == 64 && offsetof(z_stream, adler) == 96, "z_stream as on Linux");
static voidpf z_alloc(voidpf o, uInt n, uInt size) { (void)o; return ps5_malloc((size_t)n * size); }
static void z_free(voidpf o, voidpf p) { (void)o; ps5_free(p); }
static void set_heap(z_streamp z) {
  if (!z) return;
  if (!z->zalloc) { z->zalloc = z_alloc; z->opaque = NULL; }
  if (!z->zfree) z->zfree = z_free;
}
int G(inflateInit_)(z_streamp z, const char* version, int size) { set_heap(z); return inflateInit_(z, version, size); }
int G(inflateInit2_)(z_streamp z, int bits, const char* version, int size) { set_heap(z); return inflateInit2_(z, bits, version, size); }
