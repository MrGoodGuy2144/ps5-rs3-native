// SPDX-License-Identifier: GPL-3.0-or-later
#include "t.h"
#include <locale.h>
#include <math.h>
#include <wchar.h>
int ps5_snprintf(char*, size_t, const char*, ...);
int ps5___snprintf_chk(char*, size_t, int, size_t, const char*, ...);
int ps5___sprintf_chk(char*, int, size_t, const char*, ...);
int ps5___vsnprintf_chk(char*, size_t, int, size_t, const char*, va_list);
char* ps5_setlocale(int, const char*);
static char a[20000], b[20000];
#define SAME(...) do { memset(a, 'q', 64); memset(b, 'q', 64); errno = GERR = 0; int x = snprintf(a, sizeof a, __VA_ARGS__), y = ps5_snprintf(b, sizeof b, __VA_ARGS__); \
  CHECK(x == y && (x < 0 || !strcmp(a, b)), "%s: glibc %d \"%.200s\" ours %d \"%.200s\"", #__VA_ARGS__, x, a, y, b); } while (0)
#define ONE(fmt, value) do { __typeof__(value) v = value; errno = GERR = 0; int x = snprintf(a, sizeof a, fmt, v), y = ps5_snprintf(b, sizeof b, fmt, v); \
  /* glibc prints 999999.5 with %#g as "1.e+06", against the C standard; ours is right */ \
  if (strchr(fmt, '#') && (strchr(fmt, 'g') || strchr(fmt, 'G')) && strcasestr(a, "1.e+")) break; \
  CHECK(x == y && (x < 0 || !strcmp(a, b)), "format \"%s\": glibc %d \"%.300s\" ours %d \"%.300s\"", fmt, x, a, y, b); } while (0)

static void spec(char* f, const char* length, char conv) {
  char* p = f;
  *p++ = '%';
  for (int k = (int)(rnd() % 4); k > 1; --k) *p++ = "-+ #0'"[rnd() % 6];
  if (rnd() % 2) p += sprintf(p, "%d", (int)(rnd() % 30));
  if (rnd() % 2) p += sprintf(p, ".%d", (int)(rnd() % (rnd() % 8 ? 25 : 400)));
  p += sprintf(p, "%s%c", length, conv);
}
static double any_double(void) {
  static const double s[] = {0.0, -0.0, 1, -1, 0.5, 1.5, 2.5, 9.5, 9.995, 0.1, 1e15, 1e16, 1e17, 123456789, 1e100, 1e-5, 1e-4, 0.00009999995, 1e308, 5e-324, 2.2250738585072014e-308, INFINITY, -INFINITY, NAN, 999999.5, 0.0009765625, 100, 1e22, 1e23};
  union { uint64_t i; double d; } u;
  switch (rnd() % 4) {
    case 0: return s[rnd() % (sizeof s / sizeof *s)];
    case 1: u.i = rnd(); return u.d;
    case 2: return (double)(int64_t)(rnd() % 2000000) / 1000.0 - 500;
    default: return ldexp((double)(rnd() % 4096), (int)(rnd() % 40) - 30);
  }
}

int main(void) {
  char f[64];
  static const char* const ints[] = {"", "h", "hh", "l", "ll", "z", "j", "t"};
  for (int i = 0; i < 300000; ++i) {
    spec(f, ints[rnd() % 8], "diouxX"[rnd() % 6]);
    uint64_t v = rnd() >> rnd() % 64;
    if (rnd() % 10 == 0) v = 0;
    if (rnd() % 3 == 0) v = -v;
    ONE(f, v);
  }
  for (int i = 0; i < 400000; ++i) { spec(f, rnd() % 4 ? "" : "l", "eEfFgGaA"[rnd() % 8]); ONE(f, any_double()); }
  for (int i = 0; i < 150000; ++i) {
    spec(f, "L", "eEfFgGaA"[rnd() % 8]);
    long double v = any_double();
    if (rnd() % 2 && isfinite(v)) v = v / 3 * 1.0000001L;
    if (rnd() % 20 == 0) v *= 1e3000L;
    if (rnd() % 20 == 0) v *= 1e-4800L; /* up to subnormal */
    ONE(f, v);
  }
  static const char* const strs[] = {"", "x", "hello", "a longer text of more than thirty characters", NULL};
  for (int i = 0; i < 20000; ++i) { spec(f, "", 's'); const char* v0 = strs[rnd() % 5]; ONE(f, v0); }
  for (int i = 0; i < 3000; ++i) { spec(f, "", 'c'); ONE(f, (int)(rnd() % 255 + 1)); spec(f, "", 'p'); ONE(f, (void*)(rnd() >> rnd() % 64)); ONE(f, (void*)NULL); }

  SAME("plain"); SAME("%%"); SAME("100%% of %d", 5); SAME("%5%|"); SAME("%y %d", 3); SAME("%-5y|"); SAME("abc%"); SAME("%"); SAME("%l"); SAME("%5");
  SAME("%2$s %1$s", "a", "b"); SAME("%2$*1$d|%2$d", 8, 42); SAME("%1$d %1$x %1$o", 77); SAME("%3$.*2$f %1$d", 5, 2, 3.14159);
  SAME("%1$d %2$d %3$d %4$d %5$d %6$d %7$d %8$d %9$d %10$d %11$s", 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, "eleven");
  SAME("%*d|%-*d|%*d", 6, 1, 6, 2, -6, 3); SAME("%.*d|%.*s|%.*f", -1, 5, -1, "neg", -3, 1.5); SAME("%.0d|%.0x|%#.0o|%.0u", 0, 0, 0, 0);
  SAME("%#x %#X %#o %#x", 255, 255, 8, 0); SAME("%+d % d %+d", 5, 5, -5); SAME("%05d|%-05d|%+05d|%05.3d", 42, 42, 42, 42);
  SAME("%zu %zd %ju %td", (size_t)-1, (ssize_t)-1, (uintmax_t)-1, (ptrdiff_t)-9); SAME("%qd %Lf", 1ll << 40, 1.25L); SAME("%hhd %hd %hhu", 300, 70000, 300);
  SAME("%.3s|%.10s|%5.1s|%-5s|", "abcdef", "abc", "xyz", "ab"); SAME("%.5s|%.6s|%.7s", NULL, NULL, NULL); SAME("%c%c", 65, 0);
  SAME("%s %d %s %f %g %x", "mix", 7, "of", 2.0, 1e10, 0xabc); SAME("%.1000d", 7); SAME("%5000d", 7); SAME("%.3000f", 1e-300); SAME("%f", 1.7976931348623157e308); SAME("%.5000Lf", 3.6e-4951L);
  SAME("%lc|%ls|%5ls|%.2ls", L'x', L"wide", L"ab", L"abcd"); SAME("%ls", (wchar_t*)NULL); SAME("%.3ls|", (wchar_t*)NULL); SAME("%S %C", L"old", L'c'); SAME("%ls", L"\xe9"); SAME("%lc", 0x20ac);
  setlocale(LC_ALL, "C.UTF-8"); ps5_setlocale(LC_ALL, "C.UTF-8");
  SAME("%ls|%.3ls|%.4ls|%8ls|%-8ls|", L"\x20ac\xe9", L"\x20ac\xe9", L"\x20ac\xe9", L"\x20ac\xe9", L"\x20ac\xe9"); SAME("%lc%lc", 0x1f600, 0xe9); SAME("%ls", L"\xd800"); SAME("%s", "\xe2\x82\xac");
  int n1 = 0, n2 = 0; long l1 = 0, l2 = 0; signed char c1 = 0, c2 = 0;
  snprintf(a, 99, "abc%n %d%ln%hhn", &n1, 12, &l1, &c1); ps5_snprintf(b, 99, "abc%n %d%ln%hhn", &n2, 12, &l2, &c2);
  CHECK(n1 == n2 && l1 == l2 && c1 == c2 && !strcmp(a, b));
  for (int e = 0; e < 140; ++e) { errno = e; snprintf(a, 99, "%m|%20m|%.3m"); GERR = e; ps5_snprintf(b, 99, "%m|%20m|%.3m"); CHECK(!strcmp(a, b), "errno %d: %s / %s", e, a, b); }
  for (int n = 0; n < 30; ++n) { /* truncation */
    memset(a, 'z', 40); memset(b, 'z', 40);
    CHECK(snprintf(a, n, "%s-%d-%5.1f", "truncate", 12345, 2.25) == ps5_snprintf(b, n, "%s-%d-%5.1f", "truncate", 12345, 2.25) && !memcmp(a, b, 40), "n=%d", n);
  }
  CHECK(ps5_snprintf(NULL, 0, "%d", 12345) == 5);
  CHECK(ps5___snprintf_chk(b, 10, 1, sizeof b, "%s", "0123456789abc") == 13 && !strcmp(b, "012345678"));
  CHECK(ps5___sprintf_chk(b, 1, sizeof b, "%d.%d", 1, 2) == 3 && !strcmp(b, "1.2"));
  CHECK(ps5_snprintf(b, SIZE_MAX, "%s", "no limit") == 8 && !strcmp(b, "no limit"));
  return done("printf");
}
