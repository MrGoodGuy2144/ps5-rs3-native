// SPDX-License-Identifier: GPL-3.0-or-later
/* The console's side of threads.h. */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/umtx.h>
#include "core_internal.h"
#include "threads.h"

uint64_t sceKernelGetTscFrequency(void);

int host_wait(uint32_t* word, uint32_t value, int64_t ns) {
  struct _umtx_time t;
  void *size = NULL, *at = NULL;
  if (ns >= 0) {
    memset(&t, 0, sizeof t);
    t._timeout.tv_sec = ns / 1000000000;
    t._timeout.tv_nsec = ns % 1000000000;
    t._clockid = CLOCK_MONOTONIC;
    size = (void*)sizeof t;
    at = &t;
  }
  if (!_umtx_op(word, UMTX_OP_WAIT_UINT_PRIVATE, value, size, at)) return 0;
  return errno == ETIMEDOUT ? LINUX_ETIMEDOUT : errno == EINTR ? LINUX_EINTR : 0;
}
void host_wake(uint32_t* word, int count) { _umtx_op(word, UMTX_OP_WAKE_PRIVATE, (u_long)count, NULL, NULL); }

int64_t host_clock(int linux_clock) {
  clockid_t id;
  struct timespec t;
  switch (linux_clock) {
    case LINUX_CLOCK_REALTIME: case LINUX_CLOCK_REALTIME_COARSE: id = CLOCK_REALTIME; break;
    case LINUX_CLOCK_MONOTONIC: case LINUX_CLOCK_MONOTONIC_RAW: case LINUX_CLOCK_MONOTONIC_COARSE: case LINUX_CLOCK_BOOTTIME: id = CLOCK_MONOTONIC; break;
    case LINUX_CLOCK_PROCESS_CPUTIME_ID: id = CLOCK_PROCESS_CPUTIME_ID; break;
    case LINUX_CLOCK_THREAD_CPUTIME_ID: id = CLOCK_THREAD_CPUTIME_ID; break;
    default: return -1;
  }
  return clock_gettime(id, &t) ? -1 : (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
uint64_t host_tsc(void) { __builtin_ia32_lfence(); return __builtin_ia32_rdtsc(); }
uint64_t host_tsc_frequency(void) { return sceKernelGetTscFrequency(); }
int host_getpid(void) { return getpid(); }
void host_yield(void) { sched_yield(); }

int32_t sceKernelConvertUtcToLocaltime(int64_t utc, int64_t* local, void* zone, int32_t* summer_seconds);
int64_t host_zone_offset(int64_t utc, int* summer) {
  int64_t local = utc;
  int32_t dst = 0;
  *summer = 0;
  if (sceKernelConvertUtcToLocaltime(utc, &local, NULL, &dst)) return 0;
  *summer = dst != 0;
  return local - utc;
}

/* Several stacks from one piece of direct memory: the core has a table of 512 pieces. */
void* host_stack_map(uint64_t bytes) {
  static uint32_t lock;
  static char* next;
  static uint64_t left;
  const uint64_t piece = 16ull << 20;
  if (bytes >= piece / 2) return core_direct_map(bytes, 0, "a thread stack");
  low_lock(&lock);
  if (left < bytes) { next = core_direct_map(piece, 0, "thread stacks"); left = next ? piece : 0; }
  void* p = left ? next : NULL;
  if (p) { next += bytes; left -= bytes; }
  low_unlock(&lock);
  return p;
}
int host_stack_guard(void* page, uint64_t bytes) { return core_protect(page, bytes, 0); }
