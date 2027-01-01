/* What the console and the core offer, made from Linux calls, for tests on the PC. */
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "core.h"
#include "threads.h"

__thread struct guest_thread fake_thread;
int guest_thread_enter_slow(int system_thread) { (void)system_thread; return 0; }
void guest_thread_leave(void) {}
void core_run_thread_exit(struct guest_thread* t) { (void)t; }
int linux_errno(int n) { return n; }
int host_errno(int n) { return n; }
void core_heap_thread_done(void) {}
int core_owns_signal(int n) { return n == SIGSEGV || n == SIGBUS || n == SIGILL || n == SIGFPE; }
void* ps5_malloc(size_t n) { return malloc(n); }
void* ps5_calloc(size_t n, size_t s) { return calloc(n, s); }
void ps5_free(void* p) { free(p); }
_Noreturn void ps5_exit(int status) { exit(status); }
void core_random(void* b, size_t n) { if (getrandom(b, n, 0) != (ssize_t)n) abort(); }
void core_log(const char* f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); }
_Noreturn void core_die(const char* f, ...) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); abort(); }

int host_wait(uint32_t* w, uint32_t v, int64_t ns) {
  struct timespec t = {ns / 1000000000, ns % 1000000000};
  if (!syscall(SYS_futex, w, FUTEX_WAIT_PRIVATE, v, ns < 0 ? NULL : &t, NULL, 0)) return 0;
  return errno == ETIMEDOUT ? LINUX_ETIMEDOUT : errno == EINTR ? LINUX_EINTR : 0;
}
void host_wake(uint32_t* w, int n) { syscall(SYS_futex, w, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0); }
int64_t host_clock(int c) { struct timespec t; return clock_gettime(c, &t) ? -1 : t.tv_sec * 1000000000ll + t.tv_nsec; }
uint64_t host_tsc(void) { __builtin_ia32_lfence(); return __builtin_ia32_rdtsc(); }
uint64_t host_tsc_frequency(void) { return 0; } /* measured then */
void* host_stack_map(uint64_t n) { void* p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
int host_stack_guard(void* p, uint64_t n) { return mprotect(p, n, PROT_NONE); }
int host_getpid(void) { return getpid(); }
void host_yield(void) { sched_yield(); }
int64_t host_zone_offset(int64_t utc, int* summer) {
  struct tm t;
  time_t u = utc;
  localtime_r(&u, &t);
  *summer = t.tm_isdst > 0;
  return t.tm_gmtoff;
}
int* fake_errno(void) { return &fake_thread.guest_errno; }
int core_debug(void) { return 1; }
