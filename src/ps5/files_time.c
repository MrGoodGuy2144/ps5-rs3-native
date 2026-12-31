// SPDX-License-Identifier: GPL-3.0-or-later
/* strftime with glibc's flags and widths, C locale. */
#include "files_internal.h"

static int64_t seconds(const struct linux_tm* tm) {
  struct linux_tm t = *tm;
  int64_t (*mk)(struct linux_tm*) = (int64_t (*)(struct linux_tm*))core_import("mktime"); /* threads area */
  if (mk) return mk(&t);
  int64_t y = tm->tm_year + 1899ll; /* whole years before this one; without a time zone */
  return ((y - 1969) * 365 + y / 4 - y / 100 + y / 400 - 477 + tm->tm_yday) * 86400 + tm->tm_hour * 3600 + tm->tm_min * 60 + tm->tm_sec - tm->tm_gmtoff;
}

/* ---- strftime ---- */
static int iso_week(const struct linux_tm* tm, int64_t* year) {
  int wday = (tm->tm_wday + 6) % 7; /* Monday = 0 */
  int week = (tm->tm_yday - wday + 10) / 7;
  int64_t y = tm->tm_year + 1900ll;
#define LEAP(y) (!((y) % 4) && ((y) % 100 || !((y) % 400)))
  int days = LEAP(y) ? 366 : 365;
  if (week < 1) { /* belongs to the last week of the year before */
    --y;
    week = (tm->tm_yday + (LEAP(y) ? 366 : 365) - wday + 10) / 7;
  } else if (week == 53 && tm->tm_yday - wday + 3 >= days) { ++y; week = 1; }
  *year = y;
  return week;
}
struct out { char* s; size_t n, at; };
static void add(struct out* o, char c) { if (o->at < o->n) o->s[o->at] = c; ++o->at; }

/* Text with a width: spaces, or zeros with the flag 0. */
static void padded(struct out* o, const char* s, size_t len, size_t width, char pad, int up) {
  for (size_t i = len; i < width; ++i) add(o, pad == '0' ? '0' : ' ');
  for (; len--; ++s) add(o, up && (unsigned)*s - 'a' < 26 ? (char)(*s - 32) : *s);
}
static void format(struct out* o, const char* f, const struct linux_tm* tm, void* loc, int upper) {
  for (; *f; ++f) {
    if (*f != '%') { add(o, *f); continue; }
    const char* start = f++;
    char pad = 0;
    int up = upper, swap = 0;
    size_t width = 0;
    int has_width = 0;
    for (;; ++f) {
      if (*f == '_' || *f == '-' || *f == '0') pad = *f;
      else if (*f == '^') up = 1;
      else if (*f == '#') swap = 1;
      else break;
    }
    for (; c_isdigit(*f); ++f) { has_width = 1; if (width < 100000) width = width * 10 + (size_t)(*f - '0'); }
    if (*f == 'E' || *f == 'O') { /* no effect in these locales, but only some letters may have it */
      const char* wrong = *f++ == 'E' ? "aAbBdDeFgGhHIjklmMSUVwW" : "aAcDFxXY";
      if (*f && ps5_strchr(wrong, *f)) { padded(o, start, (size_t)(f + 1 - start), width, pad, up); continue; }
    }
    const char *text = NULL, *sub = NULL;
    int64_t v = 0, year;
    int digits = 0, space = 0, negative_ok = 0; /* digits: a number with this width */
    char one[2] = {0};
    int h12 = tm->tm_hour % 12 ? tm->tm_hour % 12 : 12;
#define NAME(base, i, max) ((unsigned)(i) < (max) ? ps5___nl_langinfo_l(0x20000 + (base) + (i), loc) : "?")
    switch (*f) {
      case '%': one[0] = '%'; text = one; break;
      case 'n': one[0] = '\n'; text = one; break;
      case 't': one[0] = '\t'; text = one; break;
      case 'a': text = NAME(0, tm->tm_wday, 7); up |= swap; break;
      case 'A': text = NAME(7, tm->tm_wday, 7); up |= swap; break;
      case 'b': case 'h': text = NAME(14, tm->tm_mon, 12); up |= swap; break;
      case 'B': text = NAME(26, tm->tm_mon, 12); up |= swap; break;
      case 'p': text = NAME(38, tm->tm_hour > 11, 2); break;
      case 'P': text = tm->tm_hour > 11 ? "pm" : "am"; break;
      case 'Z': text = tm->tm_zone ? tm->tm_zone : ""; break;
      case 'c': sub = ps5___nl_langinfo_l(0x20028, loc); break;
      case 'x': sub = ps5___nl_langinfo_l(0x20029, loc); break;
      case 'X': sub = ps5___nl_langinfo_l(0x2002a, loc); break;
      case 'r': sub = ps5___nl_langinfo_l(0x2002b, loc); break;
      case 'D': sub = "%m/%d/%y"; break;
      case 'F': sub = "%Y-%m-%d"; break;
      case 'R': sub = "%H:%M"; break;
      case 'T': sub = "%H:%M:%S"; break;
      case 'C': v = (tm->tm_year + 1900ll) / 100 - ((tm->tm_year + 1900ll) % 100 < 0); digits = 1; negative_ok = 1; break;
      case 'y': v = ((tm->tm_year % 100) + 100) % 100; digits = 2; break;
      case 'Y': v = tm->tm_year + 1900ll; digits = 1; negative_ok = 1; break;
      case 'G': iso_week(tm, &year); v = year; digits = 1; negative_ok = 1; break;
      case 'g': iso_week(tm, &year); v = (year % 100 + 100) % 100; digits = 2; break;
      case 'V': v = iso_week(tm, &year); digits = 2; break;
      case 'd': v = tm->tm_mday; digits = 2; break;
      case 'e': v = tm->tm_mday; digits = 2; space = 1; break;
      case 'H': v = tm->tm_hour; digits = 2; break;
      case 'I': v = h12; digits = 2; break;
      case 'k': v = tm->tm_hour; digits = 2; space = 1; break;
      case 'l': v = h12; digits = 2; space = 1; break;
      case 'j': v = tm->tm_yday + 1; digits = 3; break;
      case 'm': v = tm->tm_mon + 1; digits = 2; break;
      case 'M': v = tm->tm_min; digits = 2; break;
      case 'S': v = tm->tm_sec; digits = 2; break;
      case 'u': v = (tm->tm_wday + 6) % 7 + 1; digits = 1; break;
      case 'w': v = tm->tm_wday; digits = 1; break;
      case 'U': v = (tm->tm_yday - tm->tm_wday + 7) / 7; digits = 2; break;
      case 'W': v = (tm->tm_yday - (tm->tm_wday + 6) % 7 + 7) / 7; digits = 2; break;
      case 's': { /* padded with spaces; the sign counts as a digit */
        char b[24];
        size_t n = (size_t)ps5_snprintf(b, sizeof b, "%lld", (long long)seconds(tm));
        padded(o, b, n, width, pad, 0);
        continue;
      }
      case 'z': {
        if (tm->tm_isdst < 0) continue;
        int64_t m = tm->tm_gmtoff / 60;
        padded(o, tm->tm_gmtoff < 0 ? "-" : "+", 1, width, pad, 0); /* the width goes to the sign and to the number */
        if (m < 0) m = -m;
        v = m / 60 * 100 + m % 60;
        digits = 4;
        break;
      }
      default: /* not known: copied as it is */
        if (!*f) --f;
        padded(o, start, (size_t)(f + 1 - start), width, pad, up);
        continue;
    }
    if (digits) {
      char b[32];
      int minus = v < 0 && negative_ok;
      int n = ps5_snprintf(b, sizeof b, "%llu", minus ? 0ull - (uint64_t)v : (unsigned long long)v);
      size_t len = (size_t)(n + minus), want = pad == '-' ? width : has_width && width > (size_t)digits ? width : (size_t)digits;
      char fill = pad == '_' || pad == '-' || (space && pad != '0') ? ' ' : '0';
      if (minus && fill == '0') add(o, '-');
      for (size_t i = len; i < want; ++i) add(o, fill);
      if (minus && fill == ' ') add(o, '-');
      for (int i = 0; i < n; ++i) add(o, b[i]);
      continue;
    }
    size_t len, from = o->at;
    if (sub) { /* measure, pad, print */
      struct out count = {NULL, 0, 0};
      format(&count, sub, tm, loc, up);
      len = count.at;
    } else len = ps5_strlen(text);
    for (size_t i = len; i < width; ++i) add(o, pad == '0' ? '0' : ' ');
    if (sub) { format(o, sub, tm, loc, up); continue; }
    (void)from;
    int low = swap && (*f == 'p' || *f == 'Z');
    for (; *text; ++text) {
      char c = *text;
      if (low) c = (char)c_lower(c);
      else if (up && *f != 'P' && (unsigned)c - 'a' < 26) c = (char)(c - 32);
      add(o, c);
    }
  }
}
size_t ps5___strftime_l(char* restrict s, size_t n, const char* restrict f, const struct linux_tm* restrict tm, void* loc) {
  struct out o = {s, n, 0};
  format(&o, f, tm, loc, 0);
  if (o.at >= n) { if (n) s[n - 1] = 0; g_errno = LINUX_ERANGE; return 0; }
  s[o.at] = 0;
  return o.at;
}
size_t ps5_strftime(char* restrict s, size_t n, const char* restrict f, const struct linux_tm* restrict tm) {
  return ps5___strftime_l(s, n, f, tm, (void*)-1);
}
/* Through the narrow one; all names and formats here are ASCII, the rest is UTF-8 on the way. */
size_t ps5___wcsftime_l(int32_t* restrict s, size_t n, const int32_t* restrict f, const struct linux_tm* restrict tm, void* loc) {
  size_t len = 0, made = 0, room = 0;
  while (f[len]) ++len;
  if (__builtin_mul_overflow(n, 4, &room) || !n) return 0;
  if (room > 1 << 20) room = 1 << 20;
  char* narrow = ps5_malloc(len * 4 + 1 + room);
  if (!narrow) return 0;
  char *p = narrow, *text = narrow + len * 4 + 1;
  for (size_t i = 0; i < len; ++i) p += utf8_encode((unsigned char*)p, (uint32_t)f[i]);
  *p = 0;
  size_t got = ps5___strftime_l(text, room, narrow, tm, loc);
  for (size_t i = 0; i < got && made < n;) {
    uint32_t c;
    int k = utf8_decode(&c, (unsigned char*)text + i, got - i);
    if (k <= 0) break;
    s[made++] = (int32_t)c;
    i += (size_t)k;
  }
  ps5_free(narrow);
  if (made >= n) { s[n - 1] = 0; return 0; }
  s[made] = 0;
  return made;
}
