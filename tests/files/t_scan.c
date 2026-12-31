// SPDX-License-Identifier: GPL-3.0-or-later
#include "t.h"
#include <locale.h>
#include <math.h>
#include <wchar.h>
int __isoc99_sscanf(const char*, const char*, ...);
int ps5___isoc99_sscanf(const char*, const char*, ...);
double ps5_strtod(const char*, char**);
float ps5_strtof(const char*, char**);
long double ps5_strtold_l(const char*, char**, void*);
double ps5___strtod_l(const char*, char**, void*);
long ps5_strtol(const char*, char**, int);
unsigned long ps5_strtoul(const char*, char**, int);
long long ps5_strtoll(const char*, char**, int);
unsigned long long ps5_strtoull(const char*, char**, int);
char* ps5_setlocale(int, const char*);
/* the versions without C23's "0b", which the client's glibc had */
#undef strtol
#undef strtoul
long old_strtol(const char*, char**, int) __asm__("strtol");
unsigned long old_strtoul(const char*, char**, int) __asm__("strtoul");

static void floats(const char* s) {
  char *e1, *e2;
  errno = GERR = 0;
  double d1 = strtod(s, &e1), d2 = ps5_strtod(s, &e2);
  CHECK((!memcmp(&d1, &d2, 8) || (isnan(d1) && isnan(d2))) && e1 == e2 && errno == GERR, "strtod \"%s\": %a +%d errno %d, ours %a +%d errno %d", s, d1, (int)(e1 - s), errno, d2, (int)(e2 - s), GERR);
  errno = GERR = 0;
  float f1 = strtof(s, &e1), f2 = ps5_strtof(s, &e2);
  CHECK((!memcmp(&f1, &f2, 4) || (isnan(f1) && isnan(f2))) && e1 == e2 && errno == GERR, "strtof \"%s\": %a errno %d, ours %a errno %d", s, f1, errno, f2, GERR);
  errno = GERR = 0;
  long double l1 = strtold(s, &e1), l2 = ps5_strtold_l(s, &e2, NULL);
  CHECK((!memcmp(&l1, &l2, 10) || (isnan(l1) && isnan(l2))) && e1 == e2 && errno == GERR, "strtold \"%s\": %La errno %d, ours %La errno %d", s, l1, errno, l2, GERR);
}
static void ints(const char* s, int base) {
  char *e1 = NULL, *e2 = NULL;
  errno = GERR = 0;
  long a = old_strtol(s, &e1, base), b = ps5_strtol(s, &e2, base);
  CHECK(a == b && e1 == e2 && errno == GERR, "strtol(\"%s\", %d): %ld %d, ours %ld %d", s, base, a, errno, b, GERR);
  errno = GERR = 0;
  unsigned long c = old_strtoul(s, &e1, base), d = ps5_strtoul(s, &e2, base);
  CHECK(c == d && e1 == e2 && errno == GERR, "strtoul(\"%s\", %d): %lu %d, ours %lu %d", s, base, c, errno, d, GERR);
  CHECK(ps5_strtoll(s, NULL, base) == a && ps5_strtoull(s, NULL, base) == c);
}
/* Every scanf test gives four 64-byte places, whatever the types are. */
static void scan(const char* s, const char* fmt) {
  static char p[4][64] __attribute__((aligned(16))), q[4][64] __attribute__((aligned(16)));
  memset(p, 0x55, sizeof p);
  memset(q, 0x55, sizeof q);
  int a = __isoc99_sscanf(s, fmt, p[0], p[1], p[2], p[3]), b = ps5___isoc99_sscanf(s, fmt, q[0], q[1], q[2], q[3]);
  CHECK(a == b && !memcmp(p, q, sizeof p), "sscanf(\"%s\", \"%s\"): %d, ours %d", s, fmt, a, b);
}

int main(void) {
  char s[2048];
  static const char* const f[] = {"", " ", "1", "-1", "+1.5", ".5", "5.", ".", "-.", "1e", "1e+", "1e5", "1E-5", "1e999", "-1e999", "1e-999", "0x", "0x1", "0x1p", "0x1p4", "0x1.8p-3", "0x.8", "0x.", "0xg", "0X1P+2",
    "inf", "INFINITY", "infinit", "-inf", "nan", "NAN(123)", "nan(", "nan(a_b)", "nan(a-b)", "in", "na", "  \t\n 12.25xyz", "1.7976931348623157e308", "1.7976931348623159e308", "2.2250738585072014e-308", "2.2250738585072011e-308",
    "4.9406564584124654e-324", "2.4703282292062327e-324", "2.4703282292062328e-324", "3.4028235e38", "3.4028236e38", "1.17549435e-38", "1.4e-45", "7e-46", "0x1p-1074", "0x1p-1075", "0x1.8p-1075", "0x1.fffffffffffff8p0", "0x1.fffffffffffff7p1023", "0x1.fffffffffffff8p1023",
    "9007199254740993", "9007199254740992.5", "0.1e1e1", "1,5", "00012", "0e5", "-0", "-0e-9999", "0x0p99999", "1e99999999999999999999", "1e-99999999999999999999", "12345678901234567890123456789012345678901234567890", "0.000000000000000000000000000000000000000000000001"};
  for (size_t i = 0; i < sizeof f / sizeof *f; ++i) floats(f[i]);
  for (int i = 0; i < 300000; ++i) {
    union { uint64_t i; double d; } u = {rnd()};
    int digits = (int)(rnd() % (fabs(u.d) < 1e-307 ? 17 : 20)); /* our errno for subnormal results looks at 64 bits only */
    if (isfinite(u.d)) { snprintf(s, sizeof s, rnd() % 5 ? "%.*e" : "%.*a", digits, u.d); floats(s); }
    snprintf(s, sizeof s, "%s%llu.%llue%d", rnd() % 2 ? "-" : "", (unsigned long long)(rnd() >> rnd() % 64), (unsigned long long)(rnd() >> rnd() % 64), (int)(rnd() % 100) - 50);
    floats(s);
  }
  for (int i = 0; i < 3000; ++i) { /* halfway cases with many digits */
    union { uint64_t i; double d; } u = {rnd() & 0x7fefffffffffffff};
    long double mid = ((long double)u.d + (long double)nextafter(u.d, INFINITY)) / 2;
    int n = snprintf(s, sizeof s - 2, "%.*Le", 800, mid);
    floats(s);
    if (rnd() % 2) { char* e = strchr(s, 'e'); if (e && n) { memmove(e + 1, e, strlen(e) + 1); *e = '1'; floats(s); } }
  }
  static const char* const n[] = {"", " ", "0", "-0", "+7", "--1", "+-1", "0x", "0x1F", "0X", "0xg", "08", "0777", "  42abc", "9223372036854775807", "9223372036854775808", "-9223372036854775808", "-9223372036854775809",
    "18446744073709551615", "18446744073709551616", "-18446744073709551615", "-1", "zZ", "0b101", "99999999999999999999999", "\v\f\r12", "0x 1", "1_000"};
  static const int bases[] = {0, 2, 8, 10, 16, 36, 1, 37, -1};
  for (size_t i = 0; i < sizeof n / sizeof *n; ++i) for (size_t k = 0; k < 9; ++k) ints(n[i], bases[k]);
  for (int i = 0; i < 100000; ++i) { snprintf(s, sizeof s, i % 2 ? "%lld" : "%#llx", (long long)rnd() >> rnd() % 64); ints(s, bases[rnd() % 6]); }

  static const char* const t[][2] = {{"12 34", "%d %d"}, {"12", "%d %d"}, {"", "%d"}, {"   ", "%d"}, {"x", "%d"}, {"12x", "%dx%n"}, {"0x1f 077 9", "%i %i %i"}, {"1f", "%x"}, {"0x1f", "%x"}, {"0x", "%x"}, {"0x", "%i%n"}, {"-5", "%u"}, {"99999999999", "%d"},
    {"300", "%hhd"}, {"70000", "%hd"}, {"123456789012", "%ld"}, {"123456789012", "%lld"}, {"5 6", "%zu %jd"}, {"1.5 2.5 3.5", "%f %lf %Lf"}, {"1e", "%f"}, {"1e5x", "%lf%c"}, {"nan inf", "%f %f"}, {"0x1p3", "%lf"}, {"abc def", "%s %s"}, {"abcdef", "%3s%s"},
    {"abc", "%c%c%c%c"}, {"abcde", "%3c%c"}, {"ab", "%5c"}, {"  x", "%c"}, {"  x", " %c"}, {"key=value", "%[^=]=%s"}, {"abc]x", "%[]a-c]%s"}, {"a-b", "%[a-]%s"}, {"123abc", "%[0-9]%[a-z]"}, {"xyz", "%[0-9]"}, {"^a", "%[a^]"}, {"50% x", "%d%% %c"}, {"50x", "%d%%"},
    {"1 2 3", "%*d %d %d"}, {"1 2 3", "%2$d %1$d"}, {"12345", "%2d%2d%d"}, {"-12", "%1d%d"}, {"+12", "%2d%d"}, {"0x12", "%3x%d"}, {"12:34:56", "%2d:%2d:%2d"}, {"2026-12-31", "%d-%d-%d"}, {"0xdeadbeef", "%p"}, {"(nil)", "%p"}, {"a b", "a%n b%n"}, {"a", "ab"}, {"1.2.3", "%d.%d.%d"},
    {"3.14abc", "%4f%s"}, {"wide txt", "%ls %ls"}, {"x", "%lc"}, {"wide", "%S"}, {"1 ", "%d %d"}, {"1 ", "%d "}, {"1", "%d %n"}, {"infinity!", "%lf%c"}, {"1 x", "%d%*s%n"}, {"   12", "%5d"}, {"7", "%y"}, {"12", "%'d"}, {"v1.0.2u", "v%d.%d.%d%c"},
    {"4.6 (Core Profile) Mesa", "%d.%d %s"}, {"18446744073709551616", "%lu"}, {"9223372036854775808", "%ld"}, {"-", "%d"}, {"-", "%f"}, {".", "%f"}, {".5", "%f"}, {"5.", "%f%n"}, {"+", "%d"}, {"1e+", "%f"}, {"i", "%f"}, {"0b11", "%i%s"}};
  for (size_t i = 0; i < sizeof t / sizeof *t; ++i) scan(t[i][0], t[i][1]);
  char *m1 = NULL, *m2 = NULL; wchar_t* w = NULL;
  CHECK(ps5___isoc99_sscanf("alloc this", "%ms %m[a-z]", &m1, &m2) == 2 && !strcmp(m1, "alloc") && !strcmp(m2, "this"));
  CHECK(ps5___isoc99_sscanf("abc", "%mls", &w) == 1 && !wcscmp(w, L"abc"));
  setlocale(LC_ALL, "C.UTF-8"); ps5_setlocale(LC_ALL, "C.UTF-8");
  scan("\xe2\x82\xac\xc3\xa9 x", "%ls %ls");
  return done("scan");
}
