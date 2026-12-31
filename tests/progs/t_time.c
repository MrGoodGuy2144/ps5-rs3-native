/* Clocks, sleeping, calendar. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../check.h"
static long long now(int clock) { struct timespec t; if (clock_gettime(clock, &t)) return -1; return t.tv_sec * 1000000000ll + t.tv_nsec; }
static volatile int stop;
static volatile long long newest;
static void* watch(void* p) { /* time read by one thread is never ahead of what another reads later */
  long back = 0;
  while (!stop) { long long seen = __atomic_load_n(&newest, __ATOMIC_SEQ_CST), t = now(CLOCK_MONOTONIC); if (t < seen) ++back; __atomic_store_n(&newest, t, __ATOMIC_SEQ_CST); }
  return (void*)back;
}
static int same(const struct tm* t, int y, int mo, int d, int h, int mi, int s, int wday, int yday) {
  return t && t->tm_year == y - 1900 && t->tm_mon == mo - 1 && t->tm_mday == d && t->tm_hour == h && t->tm_min == mi && t->tm_sec == s && t->tm_wday == wday && t->tm_yday == yday;
}
int main(void) {
  for (int c = 0; c < 8; ++c) { char n[40]; sprintf(n, "clock %d", c); long long a = now(c), b = now(c); CHECK(n, a >= 0 && b >= a); }
  CHECK("unknown clock", now(77) == -1 && errno == EINVAL);
  struct timeval tv;
  time_t t = 0, u = time(&t);
  gettimeofday(&tv, NULL);
  CHECK("time and gettimeofday agree", u == t && tv.tv_sec - t >= 0 && tv.tv_sec - t < 2 && tv.tv_usec >= 0 && tv.tv_usec < 1000000 && t > 1700000000);
  static const int us[] = {0, 1, 100, 1000, 5000, 30000};
  int early = 0, late = 0;
  for (int i = 0; i < 6; ++i) {
    long long a = now(CLOCK_MONOTONIC);
    struct timespec s = {0, us[i] * 1000};
    if (i & 1 ? usleep(us[i]) : nanosleep(&s, NULL)) ++early;
    long long d = now(CLOCK_MONOTONIC) - a;
    early += d < us[i] * 1000ll - 1000;
    late += d > us[i] * 1000ll + 200000000;
  }
  CHECK("sleeps are long enough", !early);
  CHECK("and not much longer", !late);
  struct timespec bad = {0, 1000000000};
  CHECK("bad sleep", nanosleep(&bad, NULL) == -1 && errno == EINVAL);
  long long m = now(CLOCK_MONOTONIC), r = now(CLOCK_REALTIME);
  pthread_t w[4];
  for (int i = 0; i < 4; ++i) pthread_create(&w[i], NULL, watch, NULL);
  sleep(2);
  stop = 1;
  long back = 0;
  for (int i = 0; i < 4; ++i) { void* p; pthread_join(w[i], &p); back += (long)p; }
  long long dm = now(CLOCK_MONOTONIC) - m, dr = now(CLOCK_REALTIME) - r;
  CHECK("two seconds on both clocks", dm > 1999000000 && dm < 2500000000ll && dr - dm < 5000000 && dm - dr < 5000000);
  CHECK("monotonic across threads", !back);
  clock_t c = clock();
  while (now(CLOCK_MONOTONIC) - m < dm + 50000000) {}
  c = clock() - c;
  CHECK("clock() counts microseconds of work", c > 5000 && c < 2000000);

  struct tm b;
  time_t x = 0;
  CHECK("1970", same(gmtime_r(&x, &b), 1970, 1, 1, 0, 0, 0, 4, 0));
  x = 951782400; CHECK("29 February 2000", same(gmtime(&x), 2000, 2, 29, 0, 0, 0, 2, 59));
  x = 1798761599; CHECK("end of 2026", same(gmtime(&x), 2026, 12, 31, 23, 59, 59, 4, 364));
  x = -1; CHECK("before 1970", same(gmtime(&x), 1969, 12, 31, 23, 59, 59, 3, 364));
  x = 1798761599;
  struct tm l = *localtime(&x), copy = l;
  CHECK("localtime and mktime fit together", mktime(&copy) == x && copy.tm_hour == l.tm_hour && copy.tm_yday == l.tm_yday);
  struct tm odd = {.tm_year = 126, .tm_mon = 13, .tm_mday = 35, .tm_hour = 12, .tm_isdst = -1};
  CHECK("mktime puts odd values right", mktime(&odd) != -1 && odd.tm_year == 127 && odd.tm_mon == 2 && odd.tm_mday == 7 && odd.tm_hour == 12);
  CHECK("difftime", difftime(100, 40) == 60.0);
  return CHECK_END();
}
