// SPDX-License-Identifier: GPL-3.0-or-later
/* Clocks, sleeping and calendar time. The program asks for the time hundreds of
 * thousands of times per minute, so it is computed from the CPU's time stamp
 * counter and only checked against the system twice a second. */
#include <errno.h>
#include <string.h>
#include <time.h>
#include "core.h"
#include "threads.h"

#define SECOND 1000000000ll

/* ---- the fast clock: monotonic = mono + (tsc - from) * scale / 2^32 ---- */
static struct {
  uint32_t seq;      /* odd while being changed */
  uint64_t from, scale, check; /* check: ticks after which the system is asked again; 0 = not set up */
  int64_t mono, real; /* real: realtime minus monotonic */
} g_clock;
static uint32_t g_clock_lock;
static int64_t g_clock_last; /* newest system time seen */

static int64_t predict(uint64_t ticks) { return g_clock.mono + (int64_t)(((unsigned __int128)ticks * g_clock.scale) >> 32); }

static uint64_t measure_frequency(void) {
  int64_t a = host_clock(LINUX_CLOCK_MONOTONIC), b;
  uint64_t t = host_tsc();
  while ((b = host_clock(LINUX_CLOCK_MONOTONIC)) - a < SECOND / 50) host_yield();
  return (uint64_t)((unsigned __int128)(host_tsc() - t) * SECOND / (uint64_t)(b - a));
}
static void clock_check(void) {
  low_lock(&g_clock_lock);
  uint64_t tsc = host_tsc(), hz = 0;
  if (g_clock.check && tsc - g_clock.from < g_clock.check) { low_unlock(&g_clock_lock); return; } /* someone else did it */
  if (!g_clock.check && !(hz = host_tsc_frequency())) hz = measure_frequency();
  int64_t mono = host_clock(LINUX_CLOCK_MONOTONIC), real = host_clock(LINUX_CLOCK_REALTIME);
  tsc = host_tsc();
  /* After rest mode the counter may have started again: then only the system's time counts. */
  int64_t now = mono, ours = g_clock.check && tsc > g_clock.from && tsc - g_clock.from < g_clock.check * 1000 ? predict(tsc - g_clock.from) : 0;
  if (ours && ours > now && ours - now < SECOND) now = ours; /* never backwards */
  if (now < g_clock_last) now = g_clock_last;
  g_clock_last = now;
  __atomic_store_n(&g_clock.seq, g_clock.seq + 1, __ATOMIC_RELAXED);
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  if (hz) { g_clock.scale = (uint64_t)(((unsigned __int128)SECOND << 32) / hz); g_clock.check = hz / 2; }
  g_clock.from = tsc;
  g_clock.mono = now;
  g_clock.real = real - now;
  __atomic_thread_fence(__ATOMIC_SEQ_CST);
  __atomic_store_n(&g_clock.seq, g_clock.seq + 1, __ATOMIC_RELEASE);
  low_unlock(&g_clock_lock);
}
static int64_t fast_clock(int real) {
  for (int spin = 0;;) {
    uint32_t s = __atomic_load_n(&g_clock.seq, __ATOMIC_ACQUIRE);
    if (__builtin_expect(s & 1, 0)) { /* whoever changes it may have lost its processor: sleep, so that it gets one */
      if (++spin < 200) __builtin_ia32_pause(); else host_wait(&g_clock.seq, s, 50000);
      continue;
    }
    uint64_t ticks = host_tsc() - __atomic_load_n(&g_clock.from, __ATOMIC_RELAXED);
    int64_t t = predict(ticks) + (real ? g_clock.real : 0);
    uint64_t check = g_clock.check;
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&g_clock.seq, __ATOMIC_RELAXED) != s) continue;
    if (__builtin_expect(ticks >= check, 0)) { clock_check(); continue; }
    return t;
  }
}
int64_t clock_ns(int clock) {
  switch (clock) {
    case LINUX_CLOCK_REALTIME: case LINUX_CLOCK_REALTIME_COARSE: return fast_clock(1);
    case LINUX_CLOCK_MONOTONIC: case LINUX_CLOCK_MONOTONIC_RAW: case LINUX_CLOCK_MONOTONIC_COARSE: case LINUX_CLOCK_BOOTTIME: return fast_clock(0);
  }
  return host_clock(clock);
}
int64_t clock_until(int clock, const struct linux_timespec* at) {
  if (at->tv_nsec < 0 || at->tv_nsec >= SECOND) return -1;
  int64_t now = clock_ns(clock);
  if (at->tv_sec < 0) return 0;
  if (at->tv_sec > now / SECOND + 1000000000) return 1000000000 * SECOND; /* "for ever" */
  int64_t left = at->tv_sec * SECOND + at->tv_nsec - now;
  return left > 0 ? left : 0;
}

/* ---- functions of the program ---- */
int ps5_clock_gettime(int clock, struct linux_timespec* t) {
  int64_t ns = clock_ns(clock);
  if (ns < 0) { guest_set_errno(LINUX_EINVAL); return -1; }
  t->tv_sec = ns / SECOND;
  t->tv_nsec = ns % SECOND;
  return 0;
}
int ps5_clock_getres(int clock, struct linux_timespec* t) {
  if (clock < 0 || clock > LINUX_CLOCK_BOOTTIME) { guest_set_errno(LINUX_EINVAL); return -1; }
  if (t) { t->tv_sec = 0; t->tv_nsec = 1; }
  return 0;
}
int ps5_gettimeofday(struct linux_timeval* t, void* zone) {
  if (zone) memset(zone, 0, 8); /* as on Linux: always UTC */
  if (!t) return 0;
  int64_t ns = clock_ns(LINUX_CLOCK_REALTIME);
  t->tv_sec = ns / SECOND;
  t->tv_usec = ns % SECOND / 1000;
  return 0;
}
int64_t ps5_time(int64_t* out) {
  int64_t s = clock_ns(LINUX_CLOCK_REALTIME) / SECOND;
  if (out) *out = s;
  return s;
}
int64_t ps5_clock(void) { return host_clock(LINUX_CLOCK_PROCESS_CPUTIME_ID) / 1000; } /* CLOCKS_PER_SEC is a million */
double ps5_difftime(int64_t a, int64_t b) { return (double)(a - b); }

int ps5_nanosleep(const struct linux_timespec* t, struct linux_timespec* left) {
  if (t->tv_sec < 0 || t->tv_nsec < 0 || t->tv_nsec >= SECOND) { guest_set_errno(LINUX_EINVAL); return -1; }
  struct timespec in = {.tv_sec = t->tv_sec, .tv_nsec = t->tv_nsec}, out = {0};
  if (!nanosleep(&in, &out)) return 0;
  if (errno == EINTR && left) { left->tv_sec = out.tv_sec; left->tv_nsec = out.tv_nsec; }
  return guest_fail();
}
int ps5_usleep(uint32_t us) {
  struct linux_timespec t = {us / 1000000, us % 1000000 * 1000ll};
  return ps5_nanosleep(&t, NULL);
}
uint32_t ps5_sleep(uint32_t s) {
  int e = guest_self()->guest_errno;
  struct linux_timespec t = {s, 0}, left = {0, 0};
  if (!ps5_nanosleep(&t, &left)) return 0;
  guest_set_errno(e);
  return (uint32_t)(left.tv_sec + (left.tv_nsec >= SECOND / 2));
}

/* ---- calendar. Days since 1970 <-> year/month/day (Howard Hinnant's method) ---- */
static int64_t days_from(int64_t y, int m, int d) { /* m: 1..12 */
  y -= m <= 2;
  int64_t era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
  int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
static struct linux_tm* fill(int64_t t, int64_t offset, const char* zone, struct linux_tm* o) {
  int64_t s = t + offset, days = s / 86400, rest = s % 86400;
  if (rest < 0) { rest += 86400; --days; }
  int64_t z = days + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int mp = (int)((5 * doy + 2) / 153), m = mp < 10 ? mp + 3 : mp - 9;
  int64_t y = yoe + era * 400 + (m <= 2);
  if (y - 1900 > INT32_MAX || y - 1900 < INT32_MIN) { guest_set_errno(LINUX_EOVERFLOW); return NULL; }
  memset(o, 0, sizeof *o);
  o->tm_sec = (int)(rest % 60); o->tm_min = (int)(rest / 60 % 60); o->tm_hour = (int)(rest / 3600);
  o->tm_mday = (int)(doy - (153 * mp + 2) / 5 + 1); o->tm_mon = m - 1; o->tm_year = (int)(y - 1900);
  o->tm_wday = (int)(((days + 4) % 7 + 7) % 7);
  o->tm_yday = (int)(days - days_from(y, 1, 1));
  o->tm_gmtoff = offset;
  o->tm_zone = zone;
  return o;
}
/* The console's time zone: seconds east of UTC at that moment. It has no zone names;
 * like the tz database for nameless zones, the offset is the name: "+01", "-0330". */
int64_t host_zone_offset(int64_t utc, int* summer);
static const char* zone_name(int64_t offset) {
  static char names[2 * 16 * 4 + 1][8]; /* one per quarter of an hour, written once with the same text each time */
  int64_t q = offset / 900, a = offset < 0 ? -offset : offset;
  if (!offset) return "UTC";
  if (q < -64 || q > 64) return "";
  char* n = names[q + 64];
  int h = (int)(a / 3600), m = (int)(a / 60 % 60);
  n[1] = (char)('0' + h / 10); n[2] = (char)('0' + h % 10);
  if (m) { n[3] = (char)('0' + m / 10); n[4] = (char)('0' + m % 10); }
  n[0] = offset < 0 ? '-' : '+';
  return n;
}
static struct linux_tm g_tm; /* glibc's gmtime and localtime share one, too */
struct linux_tm* ps5_gmtime_r(const int64_t* t, struct linux_tm* o) { return fill(*t, 0, "GMT", o); }
struct linux_tm* ps5_gmtime(const int64_t* t) { return ps5_gmtime_r(t, &g_tm); }
struct linux_tm* ps5_localtime_r(const int64_t* t, struct linux_tm* o) {
  int summer = 0;
  int64_t offset = host_zone_offset(*t, &summer);
  o = fill(*t, offset, zone_name(offset), o);
  if (o) o->tm_isdst = summer;
  return o;
}
struct linux_tm* ps5_localtime(const int64_t* t) { return ps5_localtime_r(t, &g_tm); }

static int64_t seconds_from(const struct linux_tm* t) {
  int64_t mon = t->tm_mon, y = (int64_t)t->tm_year + 1900 + mon / 12;
  mon %= 12;
  if (mon < 0) { mon += 12; --y; }
  return (days_from(y, (int)mon + 1, 1) + t->tm_mday - 1) * 86400 + (int64_t)t->tm_hour * 3600 + (int64_t)t->tm_min * 60 + t->tm_sec;
}
int64_t ps5_timegm(struct linux_tm* t) {
  int64_t s = seconds_from(t);
  return fill(s, 0, "GMT", t) ? s : -1;
}
int64_t ps5_mktime(struct linux_tm* t) {
  int64_t local = seconds_from(t);
  int summer, want = t->tm_isdst;
  int64_t utc = local - host_zone_offset(local, &summer);
  utc = local - host_zone_offset(utc, &summer); /* right even next to a change of the clocks */
  if (want >= 0 && (want > 0) != (summer != 0)) { /* the caller counted in the other kind of time */
    int other;
    for (int64_t step = 86400 * 7; step < 86400 * 366; step += 86400 * 7) {
      int64_t o = host_zone_offset(utc - step, &other);
      if ((other != 0) == (want > 0)) { utc = local - o; break; }
    }
  }
  return ps5_localtime_r(&utc, t) ? utc : -1;
}
