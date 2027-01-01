// SPDX-License-Identifier: GPL-3.0-or-later
/* Shared between the threads*.c files; the few calls for other areas are marked. */
#pragma once
#include <stdint.h>
#include "guest_thread.h"
#include "linux_threads.h"

/* ---- what the console gives us (threads_host.c; tests/ps5/linux_host.c on the PC) ---- */
/* Sleeps while *word == value. ns < 0: no limit. 0, or LINUX_ETIMEDOUT, or LINUX_EINTR; may also return early. */
int host_wait(uint32_t* word, uint32_t value, int64_t ns);
void host_wake(uint32_t* word, int count);
int64_t host_clock(int linux_clock); /* nanoseconds by system call, -1 = no such clock */
uint64_t host_tsc(void);
uint64_t host_tsc_frequency(void);   /* 0 = unknown */
/* Memory for thread stacks, best in big pieces; NULL without memory. */
void* host_stack_map(uint64_t bytes);
int host_stack_guard(void* page, uint64_t bytes); /* no access from now on */
int host_getpid(void);
void host_yield(void);

/* ---- one per thread of the program ---- */
struct thr {
  struct thr *next, *prev;           /* list of all threads */
  void* host;                        /* the console's pthread_t */
  int tid;                           /* what gettid() says */
  int state;                         /* JOINABLE, DETACHED, ENDED */
  void* (*start)(void*);
  void *arg, *result;
  int policy, priority;              /* as the program set them */
  char name[16];
  void* stack;                       /* our block for it, NULL = made by the system */
  uint64_t stack_size;
  struct linux_stack signal_stack;   /* what the program set with sigaltstack */
  void* crash_stack;                 /* ours, in use while the program has none */
  uint64_t crash_stack_size;
  struct { uint32_t use; void* value; } keys[LINUX_KEYS_MAX];
};
struct thr* thr_self_slow(void);
static inline struct thr* thr_self(void) {
  struct thr* t = guest_self()->threads_private[0];
  return __builtin_expect(t != NULL, 1) ? t : thr_self_slow();
}
/* CORE: guest_thread_leave() calls this after the C++ thread_local destructors: runs the
 * destructors of pthread keys and forgets the thread. A second call does nothing. */
void threads_thread_ends(void);
/* CORE: before a program starts, on its first thread: gettid() == getpid() there. */
void threads_program_starts(void);
int thr_signal(int tid, int linux_signal); /* 0 or a Linux error */
int signal_self(int linux_signal);         /* the same for the calling thread */
int signal_number(int linux_signal);       /* the console's; 0 = it has none, -1 = unknown */
void signals_reset(void);                  /* no handlers, for a new program */
void signals_thread_starts(void* stack, uint64_t size); /* our own signal stack for crash reports */

/* ---- time (threads_time.c) ---- */
int64_t clock_ns(int linux_clock);   /* fast; -1 = no such clock */
int ps5_nanosleep(const struct linux_timespec* t, struct linux_timespec* left);
/* Nanoseconds from now until an absolute time, 0 if it has passed, -1 = invalid. */
int64_t clock_until(int linux_clock, const struct linux_timespec* at);

/* ---- sync (threads_sync.c) ---- */
void low_lock(uint32_t* l);
void low_unlock(uint32_t* l);
/* 0 / number woken, or -LINUX_E... ns < 0: no limit. */
int guest_futex_wait(uint32_t* word, uint32_t value, uint32_t bits, int64_t ns);
int guest_futex_wake(uint32_t* word, int count, uint32_t bits);
