// SPDX-License-Identifier: GPL-3.0-or-later
/* Checks of our own code on the console ("+native" in run-tests.txt): what cannot
 * be checked on the PC because it needs the console's thread records and memory. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <machine/sysarch.h>
#include "core_internal.h"
#include "core_layout.h"

enum { THREADS = 44 };
static int g_bad;
#define CHECK(c) do { if (!(c)) { core_log_sync("  native check failed, line %d: %s", __LINE__, #c); __atomic_store_n(&g_bad, 1, __ATOMIC_RELAXED); } } while (0)
static uint64_t base(void) { uint64_t b = 0; sysarch(AMD64_GET_FSBASE, &b); return b; }
static uint64_t ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec; }
static __thread int t_emulated;

static void* for_program(void* arg) { /* as threads*.c starts them: enter, work, leave */
  const uint64_t host = base();
  const pthread_t me = pthread_self();
  t_emulated = (int)(size_t)arg;
  CHECK(!guest_thread_entered());
  CHECK(!guest_thread_enter_slow(0) && guest_thread_entered());
  struct guest_thread* t = guest_self();
  CHECK(base() == (uint64_t)t && t->host_base == host && !((uint64_t)t & 63));
  CHECK(pthread_equal(pthread_self(), me) && t_emulated == (int)(size_t)arg); /* system threads work as before */
  char* below = (char*)t - GUEST_TLS_BYTES;
  for (unsigned i = 0; i < GUEST_TLS_BYTES; ++i) if (below[i]) { CHECK(!"thread variables start as zero"); break; }
  memset(below, (int)(size_t)arg, GUEST_TLS_BYTES);
  for (int i = 0; i < 300; ++i) {
    char* p = ps5_malloc(100 + (size_t)i * 50);
    CHECK(p != NULL);
    if (p) p[0] = 1;
    errno = i; /* the console's own errno must stay per thread, too */
    if (i % 50 == 0) usleep(500);
    CHECK(i % 50 == 0 || errno == i);
    ps5_free(p);
  }
  CHECK(guest_self() == t && below[0] == (char)(size_t)arg && below[GUEST_TLS_BYTES - 1] == (char)(size_t)arg);
  guest_thread_leave();
  CHECK(base() == host && !guest_thread_entered() && t_emulated == (int)(size_t)arg);
  return NULL;
}
static void* from_callback(void* unused) { /* a system thread that enters for a callback and just ends */
  guest_thread_enter();
  CHECK(guest_thread_entered() && guest_self()->system_thread);
  ps5_free(ps5_malloc(100));
  return unused;
}

int core_selftest(void) {
  pthread_t t[THREADS];
  g_bad = 0;
  uint64_t a = ns();
  for (int r = 0; r < 5; ++r) {
    for (size_t i = 0; i < THREADS; ++i) if (pthread_create(&t[i], NULL, r & 1 ? from_callback : for_program, (void*)(i + 1))) { CHECK(!"pthread_create"); t[i] = NULL; }
    for (int i = 0; i < THREADS; ++i) if (t[i]) pthread_join(t[i], NULL);
  }
  core_log("  5 rounds of %d threads: %llu ms", THREADS, (unsigned long long)(ns() - a) / 1000000);

  static uint8_t r1[300], r2[300]; /* more than one request each; every byte value should be spread out */
  core_random(r1, sizeof r1);
  core_random(r2, sizeof r2);
  int same = 0, used[256] = {0}, kinds = 0;
  for (size_t i = 0; i < sizeof r1; ++i) { same += r1[i] == r2[i]; if (!used[r1[i]]++) ++kinds; }
  core_log("  random bytes: %d of 300 equal in two tries, %d different values", same, kinds);
  CHECK(same < 20 && kinds > 120);

  CHECK(!guest_thread_enter_slow(0)); /* this thread, for the heap */
  a = ns();
  for (int i = 0; i < 1000000; ++i) { void* volatile p = ps5_malloc(64); ps5_free(p); }
  core_log("  malloc+free of 64 bytes: %llu ns", (unsigned long long)(ns() - a) / 1000000);
  static void* big[64];
  for (int i = 0; i < 64; ++i) big[i] = ps5_malloc(2u << 20);
  a = ns();
  for (int i = 0; i < 20000; ++i) { ps5_free(big[i & 63]); big[i & 63] = ps5_malloc(2u << 20); }
  core_log("  free+malloc of 2 MB: %llu ns", (unsigned long long)(ns() - a) / 20000);
  for (int i = 0; i < 64; ++i) ps5_free(big[i]);
  void* d = core_direct_alloc((size_t)1 << 20, "self-test");
  int zero = d != NULL;
  for (size_t i = 0; d && i < (size_t)1 << 20; ++i) if (((char*)d)[i]) { zero = 0; break; }
  CHECK(zero && !core_direct_unmap(d, (size_t)1 << 20));
  guest_thread_leave();
  return g_bad;
}
