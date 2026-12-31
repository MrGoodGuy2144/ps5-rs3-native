// SPDX-License-Identifier: GPL-3.0-or-later
/* Calendar functions: localtime, gmtime, mktime, strftime. The time zone is the
 * console's. The calendar arithmetic is musl's. */
#include "files_internal.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wall"
#pragma clang diagnostic ignored "-Wextra"
#define __secs_to_tm static secs_to_tm
#define __tm_to_secs static tm_to_secs
#include "../../third_party/musl/__secs_to_tm.c"
#include "../../third_party/musl/__year_to_secs.c"
#include "../../third_party/musl/__month_to_secs.c"
#include "../../third_party/musl/__tm_to_secs.c"
#undef tm
#pragma clang diagnostic pop

/* libkernel; the same call the console's own localtime uses */
struct timesec { int64_t t; uint32_t west_sec, dst_sec; };
int sceKernelConvertUtcToLocaltime(int64_t utc, int64_t* local, struct timesec* info, uint64_t* dst_sec);

/* Seconds east of UTC at the time t. */
static int64_t zone_offset(int64_t t, int* dst) {
  int64_t local = t;
  struct timesec info = {0};
  uint64_t dst_sec = 0;
  int r = sceKernelConvertUtcToLocaltime(t, &local, &info, &dst_sec);
  if (r) {
    CORE_LOG_ONCE("the console's time zone is not available (0x%x); using UTC", (unsigned)r);
    local = t;
    info.dst_sec = 0;
  }
  *dst = !r && info.dst_sec != 0;
  return local - t;
}
/* The console has no zone names: "UTC", "+01", "-0330" (as the tz database does). */
static const char* zone_name(int64_t off) {
  static struct { int64_t off; char name[8]; } names[16];
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  if (!off) return "UTC";
  const char* r = "???";
  pthread_mutex_lock(&lock);
  for (int i = 0; i < 16; ++i) {
    if (!names[i].name[0]) {
      int64_t a = (off < 0 ? -off : off) / 60;
      names[i].off = off;
      if (a % 60) ps5_snprintf(names[i].name, 8, "%c%02d%02d", off < 0 ? '-' : '+', (int)(a / 60 % 100), (int)(a % 60));
      else ps5_snprintf(names[i].name, 8, "%c%02d", off < 0 ? '-' : '+', (int)(a / 60 % 100));
    }
    if (names[i].off == off) { r = names[i].name; break; }
  }
  pthread_mutex_unlock(&lock);
  return r;
}

struct linux_tm* G(gmtime_r)(const int64_t* restrict t, struct linux_tm* restrict tm) {
  if (secs_to_tm(*t, tm)) { g_errno = LINUX_EOVERFLOW; return NULL; }
  tm->tm_isdst = 0;
  tm->tm_gmtoff = 0;
  tm->tm_zone = "GMT";
  return tm;
}
struct linux_tm* G(localtime_r)(const int64_t* restrict t, struct linux_tm* restrict tm) {
  int dst;
  int64_t off = zone_offset(*t, &dst), local;
  if (__builtin_add_overflow(*t, off, &local) || secs_to_tm(local, tm)) { g_errno = LINUX_EOVERFLOW; return NULL; }
  tm->tm_isdst = dst;
  tm->tm_gmtoff = off;
  tm->tm_zone = zone_name(off);
  return tm;
}
struct linux_tm* G(gmtime)(const int64_t* t) { return G(gmtime_r)(t, &files_scratch()->tm); }
struct linux_tm* G(localtime)(const int64_t* t) { return G(localtime_r)(t, &files_scratch()->tm); }

int64_t G(mktime)(struct linux_tm* tm) {
  int64_t wall = tm_to_secs(tm);
  int dst, want = tm->tm_isdst;
  int64_t t = wall - zone_offset(wall, &dst); /* then once more with the offset of that moment */
  t = wall - zone_offset(t, &dst);
  int64_t off = zone_offset(t, &dst);
  if (want >= 0 && dst != !!want) { /* the caller's clock ran an hour differently - if this zone has summer time at all */
    int other;
    (void)zone_offset(t - 182 * 86400, &other);
    if (other == dst) (void)zone_offset(t - 91 * 86400, &other);
    if (other == dst) (void)zone_offset(t + 91 * 86400, &other);
    if (other != dst) t += want ? -3600 : 3600;
  }
  (void)off;
  struct linux_tm r;
  if (!G(localtime_r)(&t, &r)) return -1;
  *tm = r;
  return t;
}
double G(difftime)(int64_t a, int64_t b) { return (double)(a - b); }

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

static void format(struct out* o, const char* f, const struct linux_tm* tm, void* loc, int upper) {
  for (; *f; ++f) {
    if (*f != '%') { add(o, *f); continue; }
    const char* start = f++;
    char pad = 0;
    int up = upper, swap = 0;
    size_t width = 0;
    int has_width = 0;
    for (;; ++f) {
      if (*f == '_' || *f == '-' || *f == '0' || *f == '+') pad = *f;
      else if (*f == '^') up = 1;
      else if (*f == '#') swap = 1;
      else break;
    }
    for (; c_isdigit(*f); ++f) { has_width = 1; if (width < 100000) width = width * 10 + (size_t)(*f - '0'); }
    if (*f == 'E' || *f == 'O') ++f;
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
      case 'C': v = (tm->tm_year + 1900ll) / 100 - ((tm->tm_year + 1900ll) % 100 < 0); digits = 2; negative_ok = 1; break;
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
      case 's': { struct linux_tm t = *tm; v = G(mktime)(&t); digits = 1; negative_ok = 1; break; }
      case 'z': {
        if (tm->tm_isdst < 0) continue;
        int64_t m = tm->tm_gmtoff / 60;
        add(o, tm->tm_gmtoff < 0 ? '-' : '+');
        if (m < 0) m = -m;
        v = m / 60 * 100 + m % 60;
        digits = 4;
        if (width) --width;
        break;
      }
      default: /* not known: copied as it is */
        if (!*f) --f;
        for (; start <= f; ++start) add(o, *start);
        continue;
    }
    if (digits) {
      char b[32];
      int minus = v < 0 && negative_ok;
      int n = ps5_snprintf(b, sizeof b, "%llu", minus ? 0ull - (uint64_t)v : (unsigned long long)v);
      size_t len = (size_t)(n + minus), want = pad == '-' ? 0 : has_width && width > (size_t)digits ? width : (size_t)digits;
      char fill = pad == '_' || (space && pad != '0' && pad != '+') ? ' ' : '0';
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
    if (pad != '-') for (size_t i = len; i < width; ++i) add(o, pad == '0' || pad == '+' ? '0' : ' ');
    if (sub) { format(o, sub, tm, loc, up); continue; }
    (void)from;
    int low = swap && (*f == 'p' || *f == 'Z');
    for (; *text; ++text) {
      char c = *text;
      if (low) c = (char)c_lower(c);
      else if (up && (unsigned)c - 'a' < 26) c = (char)(c - 32);
      add(o, c);
    }
  }
}
size_t G(__strftime_l)(char* restrict s, size_t n, const char* restrict f, const struct linux_tm* restrict tm, void* loc) {
  struct out o = {s, n, 0};
  format(&o, f, tm, loc, 0);
  if (o.at >= n) { if (n) s[n - 1] = 0; g_errno = LINUX_ERANGE; return 0; }
  s[o.at] = 0;
  return o.at;
}
size_t G(strftime)(char* restrict s, size_t n, const char* restrict f, const struct linux_tm* restrict tm) {
  return G(__strftime_l)(s, n, f, tm, (void*)-1);
}
/* Through the narrow one; all names and formats here are ASCII, the rest is UTF-8 on the way. */
size_t G(__wcsftime_l)(int32_t* restrict s, size_t n, const int32_t* restrict f, const struct linux_tm* restrict tm, void* loc) {
  size_t len = 0, made = 0, room = 0;
  while (f[len]) ++len;
  if (__builtin_mul_overflow(n, 4, &room) || !n) return 0;
  if (room > 1 << 20) room = 1 << 20;
  char* narrow = ps5_malloc(len * 4 + 1 + room);
  if (!narrow) return 0;
  char *p = narrow, *text = narrow + len * 4 + 1;
  for (size_t i = 0; i < len; ++i) p += utf8_encode((unsigned char*)p, (uint32_t)f[i]);
  *p = 0;
  size_t got = G(__strftime_l)(text, room, narrow, tm, loc);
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
