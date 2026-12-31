// SPDX-License-Identifier: GPL-3.0-or-later
/* errno of the libm functions (the values come from the PC's libm here, so they
 * say nothing about the console's; tests/progs/libm.c checks those there). */
#include "t.h"
#include <math.h>
#define F1(X) X(acos) X(asin) X(sin) X(cos) X(tan) X(exp) X(log) X(log2) X(log10)
#define F1F(X) X(acosf) X(asinf) X(sinf) X(cosf) X(tanf) X(expf) X(logf)
#define D(n) double ps5_##n(double);
#define DF(n) float ps5_##n(float);
F1(D) F1F(DF)
double ps5_pow(double, double), ps5_fmod(double, double);
float ps5_powf(float, float), ps5_fmodf(float, float), ps5_fmaf(float, float, float), ps5_ldexpf(float, int);
static const double v[] = {0.0, -0.0, 1, -1, 0.5, -0.5, 2, -2, 3, 10, 0.1, 1e-300, 1e300, -1e300, 5e-324, 709, 710, -745, -746, -740, 88, 89, -103, -104, -100, 1024, 1e-40, 3e38, 1.0000001, INFINITY, -INFINITY, NAN};
#define NV (sizeof v / sizeof *v)
static void check(const char* name, double x, double y, double a, int e, double b) { CHECK(((isnan(a) && isnan(b)) || (a == b && signbit(a) == signbit(b))) && e == GERR, "%s(%g, %g) = %g errno %d, ours %g errno %d", name, x, y, a, e, b, GERR); }
#define ONE(n) for (size_t i = 0; i < NV; ++i) { errno = GERR = 0; double r = n(v[i]); int e = errno; check(#n, v[i], 0, r, e, ps5_##n(v[i])); }
#define ONEF(n) for (size_t i = 0; i < NV; ++i) { errno = GERR = 0; double r = n((float)v[i]); int e = errno; check(#n, v[i], 0, r, e, ps5_##n((float)v[i])); }
#define TWO(n, T) for (size_t i = 0; i < NV; ++i) for (size_t k = 0; k < NV; ++k) { errno = GERR = 0; double r = n((T)v[i], (T)v[k]); int e = errno; check(#n, v[i], v[k], r, e, ps5_##n((T)v[i], (T)v[k])); }
int main(void) {
  F1(ONE) F1F(ONEF) TWO(pow, double) TWO(fmod, double) TWO(powf, float) TWO(fmodf, float)
  for (size_t i = 0; i < NV; ++i) for (int n = -300; n < 300; n += 7) { errno = GERR = 0; double r = ldexpf((float)v[i], n); int e = errno; check("ldexpf", v[i], n, r, e, ps5_ldexpf((float)v[i], n)); }
  for (int i = 0; i < 100000; ++i) { union { uint32_t u; float f; } a = {(uint32_t)rnd()}, b = {(uint32_t)rnd()}, c = {(uint32_t)rnd()}; float x = fmaf(a.f, b.f, c.f), y = ps5_fmaf(a.f, b.f, c.f); CHECK(x == y || (isnan(x) && isnan(y))); }
  return done("libm errno");
}
