// SPDX-License-Identifier: GPL-3.0-or-later
/* Text to numbers and sscanf. The number readers are musl's (exact rounding);
 * files_vsscanf is musl's vfscanf.c (MIT) reduced to strings, with glibc's rules
 * where they differ. */
#include "files_internal.h"
#include <float.h>
#include <math.h>
/* the SDK's macros use _Generic and warn */
#undef isfinite
#undef isnan
#undef signbit
#define isfinite(x) __builtin_isfinite(x)
#define isnan(x) __builtin_isnan(x)
#define signbit(x) __builtin_signbit(x)
#undef errno
#define errno g_errno
#undef isspace
#undef isdigit
#define isspace c_isspace
#define isdigit c_isdigit

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#pragma clang diagnostic ignored "-Wbitwise-op-parentheses"
#pragma clang diagnostic ignored "-Wshift-op-parentheses"
#pragma clang diagnostic ignored "-Wlogical-op-parentheses"
#undef copysignl
#undef fabsl
#define copysignl __builtin_copysignl
#define fabsl __builtin_fabsl
#define fmodl m_fmodl
#define scalbnl m_scalbnl
#undef scalbn
#define scalbn m_scalbnl
static long double m_scalbnl(long double, int);
static long double m_fmodl(long double, long double);
#include "../../third_party/musl/scalbnl.c"
#include "../../third_party/musl/fmodl.c"
#define __floatscan m_floatscan
#define __intscan m_intscan
#define hidden static
#include "../../third_party/musl/floatscan.c"
#include "../../third_party/musl/intscan.c"
#pragma clang diagnostic pop

/* ---- strtod family ---- */
/* "inf" and "nan" are no overflow. */
static int is_word(const char* s) {
  while (c_isspace(*s)) ++s;
  if (*s == '+' || *s == '-') ++s;
  return !c_isdigit(*s) && *s != '.';
}
/* A digit other than 0 before the exponent: a result of zero is an underflow. */
static int has_digit(const char* s) {
  while (c_isspace(*s)) ++s;
  if (*s == '+' || *s == '-') ++s;
  const int hex = s[0] == '0' && c_lower(s[1]) == 'x';
  if (hex) s += 2;
  for (;; ++s) {
    if (*s == '0' || *s == '.') continue;
    return c_isdigit(*s) || (hex && (unsigned)c_lower(*s) - 'a' < 6);
  }
}
/* precision 0 float, 1 double, 2 long double; the result is already rounded for it.
 * errno as in glibc: ERANGE when too large, or when a subnormal result (or zero) is not exact. */
static long double to_float(const char* s, char** end, int precision) {
  static const long double smallest[] = {FLT_MIN, DBL_MIN, LDBL_MIN};
  const int saved = errno;
  FILE f = {.rpos = (const unsigned char*)s};
  shlim(&f, 0);
  long double y = m_floatscan(&f, precision, 1);
  if (end) *end = (char*)s + shcnt(&f);
  int range = errno == ERANGE && saved != ERANGE;
  if (!shcnt(&f)) range = 0;
  else if (precision < 2) {
    const long double narrow = precision ? (long double)(double)y : (long double)(float)y;
    if (!isfinite(narrow) || fabsl(narrow) < smallest[precision]) {
      f = (FILE){.rpos = (const unsigned char*)s}; /* again with 64 bits: was anything lost? */
      shlim(&f, 0);
      const long double whole = m_floatscan(&f, 2, 1);
      range = !is_word(s) && (whole != narrow || !isfinite(whole) || (whole == 0 && has_digit(s)));
    } else range = 0;
  }
  errno = range ? ERANGE : saved;
  if (y == 0) { while (c_isspace(*s)) ++s; if (*s == '-' && shcnt(&f)) y = -0.0L; } /* musl forgets it for tiny hexadecimal numbers */
  return y;
}
float ps5_strtof(const char* restrict s, char** restrict end) { return (float)to_float(s, end, 0); }
double ps5_strtod(const char* restrict s, char** restrict end) { return (double)to_float(s, end, 1); }
float ps5___strtof_l(const char* restrict s, char** restrict end, void* l) { (void)l; return ps5_strtof(s, end); }
double ps5___strtod_l(const char* restrict s, char** restrict end, void* l) { (void)l; return ps5_strtod(s, end); }
long double ps5_strtold_l(const char* restrict s, char** restrict end, void* l) { (void)l; return to_float(s, end, 2); }

/* ---- strtol family ---- */
static uint64_t to_int(const char* s, char** end, int base, uint64_t limit) {
  FILE f = {.rpos = (const unsigned char*)s};
  if (base < 0 || base == 1 || base > 36) { errno = LINUX_EINVAL; return 0; } /* glibc leaves *end alone */
  shlim(&f, 0);
  const int saved = errno;
  uint64_t y = m_intscan(&f, (unsigned)base, 1, limit);
  if (!shcnt(&f)) errno = saved; /* no number: glibc reports it only through *end */
  if (end) *end = (char*)s + shcnt(&f);
  return y;
}
int64_t ps5_strtol(const char* restrict s, char** restrict end, int base) { return (int64_t)to_int(s, end, base, 0ull + LLONG_MIN); }
uint64_t ps5_strtoul(const char* restrict s, char** restrict end, int base) { return to_int(s, end, base, ULLONG_MAX); }
int64_t ps5_strtoll(const char* restrict s, char** restrict end, int base) { return ps5_strtol(s, end, base); }
uint64_t ps5_strtoull(const char* restrict s, char** restrict end, int base) { return ps5_strtoul(s, end, base); }

/* ---- sscanf ---- */
enum { SIZE_hh = -2, SIZE_h, SIZE_def, SIZE_l, SIZE_L, SIZE_ll };
static void store_int(void* dest, int size, uint64_t i) {
  if (!dest) return;
  switch (size) {
    case SIZE_hh: *(char*)dest = (char)i; break;
    case SIZE_h: *(short*)dest = (short)i; break;
    case SIZE_def: *(int*)dest = (int)i; break;
    default: *(int64_t*)dest = (int64_t)i; break; /* l, ll, j, z, t and L */
  }
}
static void* arg_n(va_list ap, unsigned n) {
  va_list ap2;
  va_copy(ap2, ap);
  while (n-- > 1) (void)va_arg(ap2, void*);
  void* p = va_arg(ap2, void*);
  va_end(ap2);
  return p;
}
static void skip_space(FILE* f) {
  shlim(f, 0);
  while (c_isspace(shgetc(f))) {}
  shunget(f);
}
/* Reads the set of a %[; returns the position of the closing bracket or NULL. */
static const unsigned char* read_set(const unsigned char* p, unsigned char set[257]) {
  int invert = *p == '^';
  if (invert) ++p;
  ps5_memset(set, invert, 257);
  set[0] = 0; /* end of input */
  if (*p == '-') ++p, set[1 + '-'] = (unsigned char)!invert;
  else if (*p == ']') ++p, set[1 + ']'] = (unsigned char)!invert;
  for (; *p != ']'; ++p) {
    if (!*p) return NULL;
    if (*p == '-' && p[1] && p[1] != ']') { int c = p[-1]; for (++p; c < *p; ++c) set[1 + c] = (unsigned char)!invert; }
    set[1 + *p] = (unsigned char)!invert;
  }
  return p;
}

int files_vsscanf(const char* s, const char* fmt, va_list ap) {
  FILE src = {.rpos = (const unsigned char*)s, .rend = (const unsigned char*)s + ps5_strlen(s)}, *f = &src;
  int matches = 0, positional = 0;
  const int saved = errno;
  unsigned char set[257];
  for (const unsigned char* p = (const unsigned char*)fmt; *p; ++p) {
    if (c_isspace(*p)) { while (c_isspace(p[1])) ++p; skip_space(f); continue; }
    if (*p != '%' || p[1] == '%') {
      if (*p == '%') { ++p; skip_space(f); }
      shlim(f, 0);
      int c = shgetc(f);
      if (c < 0) goto input_fail;
      if (c != *p) return matches;
      continue;
    }
    ++p;
    void* dest = NULL;
    int skip = 0, alloc = 0, width = 0, size = SIZE_def;
    if (*p == '*') { skip = 1; ++p; }
    else if (c_isdigit(*p) && p[1] == '$') { positional = 1; dest = arg_n(ap, *p - '0'); p += 2; }
    for (; *p == '\''; ++p) {} /* grouping: none in these locales */
    for (; c_isdigit(*p); ++p) width = width > INT_MAX / 10 - 1 ? INT_MAX : 10 * width + *p - '0';
    if (*p == 'm') { alloc = !skip; ++p; }
    switch (*p) {
      case 'h': if (*++p == 'h') { ++p; size = SIZE_hh; } else size = SIZE_h; break;
      case 'l': if (*++p == 'l') { ++p; size = SIZE_ll; } else size = SIZE_l; break;
      case 'q': case 'j': ++p; size = SIZE_ll; break;
      case 'z': case 't': ++p; size = SIZE_l; break;
      case 'L': ++p; size = SIZE_L; break;
      default: break;
    }
    int t = *p;
    if (t == 'C' || t == 'S') { t |= 32; size = SIZE_l; }
    if (!t || !ps5_strchr("diouxXaAeEfFgGsc[pn", t)) return matches; /* unknown conversion */
    if (!skip && !positional) dest = va_arg(ap, void*);
    const ptrdiff_t so_far = (const char*)f->rpos - s;
    if (t == 'n') { store_int(dest, size, (uint64_t)so_far); continue; }
    if (t == 'c') { if (width < 1) width = 1; }
    else if (t == '[') { if (!(p = read_set(p + 1, set))) goto input_fail; }
    else skip_space(f);
    shlim(f, width);
    if (shgetc(f) < 0) goto input_fail;
    shunget(f);

    if (t == 'c' || t == 's' || t == '[') {
      if (t != '[') {
        ps5_memset(set, 1, sizeof set);
        set[0] = 0;
        if (t == 's') { ps5_memset(&set[1 + '\t'], 0, 5); set[1 + ' '] = 0; }
      }
      const unsigned char* from = f->rpos;
      int c;
      while (set[(c = shgetc(f)) + 1]) {}
      shunget(f);
      const size_t n = (size_t)shcnt(f), zero = t != 'c';
      if (!n) return matches;
      if (skip) continue;
      const size_t unit = size >= SIZE_l ? 4 : 1;
      void* out = dest;
      if (alloc) {
        *(void**)dest = NULL;
        out = ps5_malloc((n + zero) * unit);
        if (!out) return matches ? matches : LINUX_EOF;
      }
      if (unit == 1) { ps5_memcpy(out, from, n); if (zero) ((char*)out)[n] = 0; }
      else {
        int32_t* w = out;
        for (size_t i = 0; i < n;) {
          uint32_t wc;
          int k = files_is_utf8() ? utf8_decode(&wc, from + i, n - i) : from[i] < 128 ? (wc = from[i], 1) : -1;
          if (k <= 0) { if (alloc) ps5_free(out); errno = LINUX_EILSEQ; goto input_fail; }
          *w++ = (int32_t)wc;
          i += (size_t)k;
        }
        if (zero) *w = 0;
      }
      if (alloc) *(void**)dest = out;
      if (t == 'c' && n < (size_t)width) goto input_fail; /* the text ended too early */
      ++matches;
      continue;
    }
    if (t == 'p' && !ps5_strncmp((const char*)f->rpos, "(nil)", 5) && (!width || width >= 5)) { /* what %p prints for NULL */
      f->rpos += 5;
      if (dest) { *(void**)dest = NULL; ++matches; }
      continue;
    }
    if (ps5_strchr("aAeEfFgG", t)) {
      long double y = m_floatscan(f, size == SIZE_l || size == SIZE_ll ? 1 : size == SIZE_L ? 2 : 0, 0);
      if (!shcnt(f)) { errno = saved; return matches; }
      if (dest) {
        if (size == SIZE_L) *(long double*)dest = y;
        else if (size == SIZE_l || size == SIZE_ll) *(double*)dest = (double)y;
        else *(float*)dest = (float)y;
      }
    } else {
      const unsigned base = t == 'd' || t == 'u' ? 10 : t == 'i' ? 0 : t == 'o' ? 8 : 16;
      const int is_signed = t == 'd' || t == 'i';
      uint64_t x = m_intscan(f, base, 0, is_signed ? 0ull + LLONG_MIN : ULLONG_MAX); /* like strtol: too big gives the limit */
      if (!shcnt(f)) { errno = saved; return matches; }
      if (t == 'p') { if (dest) *(uint64_t*)dest = x; }
      else store_int(dest, size, x);
    }
    if (dest) ++matches;
  }
  return matches;
input_fail:
  return matches ? matches : LINUX_EOF;
}
int ps5___isoc99_sscanf(const char* restrict s, const char* restrict fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  int r = files_vsscanf(s, fmt, ap);
  va_end(ap);
  return r;
}
