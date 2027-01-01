// SPDX-License-Identifier: GPL-3.0-or-later
/* libm functions for which glibc sets errno. */
#include "files_internal.h"
#include <math.h>
void sincos(double, double*, double*); /* the console has them, the SDK's math.h does not */
void sincosf(float, float*, float*);

/* ---- libm: the console's function, then glibc's errno ----
 * EDOM: the result is NaN although no argument is. ERANGE: too large, or a pole. */
#define ONE(own, name, T, limits) T own(T x) { \
  T r = name(x); \
  if (__builtin_expect(!__builtin_isfinite(r), 0) && !__builtin_isnan(x)) { \
    if (__builtin_isnan(r)) g_errno = LINUX_EDOM; else if (limits && __builtin_isfinite(x)) g_errno = LINUX_ERANGE; \
  } \
  return r; }
ONE(ps5_acos, acos, double, 0) ONE(ps5_acosf, acosf, float, 0) ONE(ps5_asin, asin, double, 0) ONE(ps5_asinf, asinf, float, 0)
ONE(ps5_sin, sin, double, 0) ONE(ps5_sinf, sinf, float, 0) ONE(ps5_cos, cos, double, 0) ONE(ps5_cosf, cosf, float, 0) ONE(ps5_tan, tan, double, 1) ONE(ps5_tanf, tanf, float, 1)
ONE(ps5_log, log, double, 1) ONE(ps5_logf, logf, float, 1) ONE(ps5_log2, log2, double, 1) ONE(ps5_log10, log10, double, 1)
#define EXP(own, name, T) T own(T x) { \
  T r = name(x); \
  if (__builtin_expect(!__builtin_isfinite(r) || r == 0, 0) && __builtin_isfinite(x)) g_errno = LINUX_ERANGE; \
  return r; }
EXP(ps5_exp, exp, double) EXP(ps5_expf, expf, float)
#define TWO(own, name, T, underflow) T own(T x, T y) { \
  if (underflow && x == 1) return 1; /* pow: also for NaN, where the console says NaN */ \
  T r = name(x, y); \
  if (__builtin_expect(!__builtin_isfinite(r), 0)) { \
    if (__builtin_isnan(r)) { if (!__builtin_isnan(x) && !__builtin_isnan(y)) g_errno = LINUX_EDOM; } \
    else if (__builtin_isfinite(x) && __builtin_isfinite(y)) g_errno = LINUX_ERANGE; \
  } else if (underflow && r == 0 && x != 0 && __builtin_isfinite(x) && __builtin_isfinite(y)) g_errno = LINUX_ERANGE; \
  return r; }
TWO(ps5_pow, pow, double, 1) TWO(ps5_powf, powf, float, 1) TWO(ps5_fmod, fmod, double, 0) TWO(ps5_fmodf, fmodf, float, 0)
float ps5_ldexpf(float x, int n) {
  float r = ldexpf(x, n);
  if (__builtin_isfinite(x) && x != 0 && (!__builtin_isfinite(r) || r == 0)) g_errno = LINUX_ERANGE;
  return r;
}
void ps5_sincos(double x, double* s, double* c) { sincos(x, s, c); if (__builtin_isinf(x)) g_errno = LINUX_EDOM; }
void ps5_sincosf(float x, float* s, float* c) { sincosf(x, s, c); if (__builtin_isinf(x)) g_errno = LINUX_EDOM; }
/* one instruction; a library function may compute it in many steps */
__attribute__((target("fma"))) float ps5_fmaf(float a, float b, float c) { return __builtin_fmaf(a, b, c); }
