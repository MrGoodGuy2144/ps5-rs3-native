/* Files area on the console: printf, scanf, strings, locale, wide characters, strftime, iconv, libm.
 * Prints results; they are compared with those of the PC. libm: 12 digits, the last ones may differ. */
#define _GNU_SOURCE
#include <errno.h>
#include <float.h>
#include <iconv.h>
#include <langinfo.h>
#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>
#define M1(f, x) do { errno = 0; volatile double v = x; double r = f(v); printf(#f "(%g) = %.12g errno %d\n", (double)x, isnan(r) ? NAN : r == 0 ? 0.0 : r, errno); } while (0)
#define M2(f, x, y) do { errno = 0; volatile double v = x, w = y; double r = f(v, w); printf(#f "(%g, %g) = %.12g errno %d\n", (double)x, (double)y, isnan(r) ? NAN : r, errno); } while (0)
#define F1(f, x) do { errno = 0; volatile float v = x; float r = f(v); printf(#f "(%g) = %.6g errno %d\n", (double)x, (double)(isnan(r) ? NAN : r == 0 ? 0 : r), errno); } while (0)
int main(void) {
  printf("%5d|%-5d|%05d|%+d|%x|%#o|%llu|%hhd\n", 42, 42, 42, 42, 0xbeef, 8, 18446744073709551615ull, 300);
  printf("%.3f|%10.2e|%g|%g|%a|%.0f|%Lf|%s|%.3s|%c|%p|%%\n", 3.14159, 12345.678, 1e-5, 1e100, 1.5, 2.5, 1.25L, "text", "abcdef", 'c', (void*)0x1234);
  printf("%2$s %1$s|%3$*4$d|\n", "world", "hello", 7, 5);
  printf("%.17g %.17g %.17g\n", 0.1, DBL_MAX, DBL_TRUE_MIN);
  double d; float f; int a, b, n; unsigned x; char s[50], t[50];
  n = sscanf("12 0x1f 3.5 2.5 word key=val", "%d %x %lf %f %49s %3[a-z]", &a, &x, &d, &f, s, t); printf("%d: %d %x %g %g %s %s\n", n, a, x, d, f, s, t);
  static const char* const num[] = {"0.1", "1e400", "1e-400", "0x1.8p3", "inf", "9007199254740993", "2.2250738585072011e-308", "abc"};
  for (int i = 0; i < 8; ++i) { char* e; errno = 0; d = strtod(num[i], &e); printf("strtod %s = %.17g rest \"%s\" errno %d\n", num[i], d, e, errno); }
  errno = 0; printf("%ld ", strtol("99999999999999999999", NULL, 10)); printf("%d %lx\n", errno, strtoul("-1", NULL, 0));

  static char m[300], k[300]; int ok = 1;
  for (int from = 0; from < 40; ++from) for (int len = 0; len < 200; ++len) { memset(m, 0, 300); memset(m + from, 'x', len); ok &= strlen(m + from) == (size_t)len; memcpy(k + 5, m + from, len); ok &= !memcmp(k + 5, m + from, len); if (len) ok &= !memchr(m + from, 'y', len) && memchr(m, 'x', 300) == m + from; }
  printf("strings %d %d %d %s\n", ok, strcmp("abc", "abd") < 0, strncasecmp("ABCx", "abcy", 3), strstr("find the word", "the"));
  for (int e = 0; e < 5; ++e) printf("%s; ", strerror(e)); puts(strerror(4000));
  srand(1); printf("rand %d ", rand()); printf("%d\n", rand());

  locale_t l = newlocale(LC_ALL_MASK, "C.UTF-8", NULL); printf("locale %d %s %s\n", l != NULL, nl_langinfo_l(CODESET, l), setlocale(LC_ALL, NULL));
  printf("%s %s %d\n", setlocale(LC_ALL, "C.UTF-8"), localeconv()->decimal_point, (int)MB_CUR_MAX);
  wchar_t w[20]; const char* p = "a\xe2\x82\xac\xf0\x9f\x98\x80"; mbstate_t st = {0}; n = (int)mbsrtowcs(w, &p, 20, &st); printf("%d %x %x %x %d %d\n", n, w[0], w[1], w[2], !!iswctype_l(L'a', wctype_l("alpha", l), l), (int)wcslen(w)); freelocale(l);
  struct tm tm = {.tm_year = 126, .tm_mon = 11, .tm_mday = 31, .tm_hour = 23, .tm_min = 5, .tm_sec = 9, .tm_wday = 4, .tm_yday = 364}; strftime(m, 300, "%Y-%m-%d %H:%M:%S %a %A %b %B %j %U %V %G %p %e %y %%", &tm); puts(m);
  iconv_t c = iconv_open("UTF-16LE", "UTF-8"); char *i = "\xe2\x82\xac!", *o = m; size_t il = 4, ol = 300; n = (int)iconv(c, &i, &il, &o, &ol); printf("iconv %d %d %02x%02x%02x%02x\n", n, (int)ol, m[0] & 255, m[1] & 255, m[2] & 255, m[3] & 255); iconv_close(c);

  M1(sin, 1); M1(sin, 1e6); M1(sin, INFINITY); M1(cos, 2); M1(tan, 1.5); M1(asin, .3); M1(acos, 2); M1(acos, -.3); M1(atan, 5); M1(exp, 1); M1(exp, 1000); M1(exp, -1000); M1(log, 10); M1(log, 0); M1(log, -1); M1(log2, 10); M1(log10, 5); M1(cbrt, 20);
  M2(pow, 2, .5); M2(pow, 10, 300); M2(pow, 10, 400); M2(pow, 0, -1); M2(pow, -8, 3); M2(pow, -8, .5); M2(pow, 1, NAN); M2(atan2, 1, -1); M2(atan2, -0.0, -1); M2(fmod, 10, 3); M2(fmod, -7.5, 2); M2(fmod, 1, 0);
  F1(sinf, 1); F1(cosf, 2); F1(tanf, 1); F1(asinf, .5); F1(acosf, .5); F1(atanf, 3); F1(expf, 2); F1(expf, 100); F1(logf, 7); F1(logf, 0); F1(ceilf, 1.2); F1(roundf, 2.5); F1(roundf, -2.5); F1(truncf, -1.9);
  volatile float q = .1f, r = 10; volatile double y = 3.75; double ip; float ipf; printf("%.9g %.6g %.6g ", fmaf(q, r, -1), ldexpf(q, 5), powf(r, q)); d = modf(y, &ip); printf("%g %g ", d, ip); f = modff(-1.25f, &ipf); printf("%g %g ", f, ipf); d = frexp(y, &a); printf("%g %d\n", d, a);
  volatile float ang = 1; float sf, cf; double sd, cd; sincosf(ang, &sf, &cf); sincos(y, &sd, &cd); printf("%.6g %.6g %.12g %.12g\n", sf, cf, sd, cd);
  return 0;
}
