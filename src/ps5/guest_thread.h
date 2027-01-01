// SPDX-License-Identifier: GPL-3.0-or-later
/* The per-thread block of the Linux program on the PS5 ("shift C" in
 * docs/ps5-design.md):
 *
 *   low                                                  high
 *   | program's thread variables, 0xfca0 zero bytes | struct guest_thread |
 *                                                     ^ N = %fs base while entered
 *
 * Rules for all areas:
 * - Call guest_thread_enter() before running program code on a thread that may
 *   not have entered yet (callbacks, signal handlers). It is cheap otherwise.
 * - A thread started for the program calls guest_thread_leave() as its very last
 *   step, after all of the program's destructors. Threads of the system libraries
 *   that only entered for a callback leave by themselves when they end.
 * - Never use %fs directly, never _Thread_local without -femulated-tls. */
#pragma once
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include "linux_abi.h"

#define GUEST_TLS_BYTES 0xfca0u
#define GUEST_MAGIC 0x5253334755455354ull /* "RS3GUEST" */
#define CALL_RING 64                      /* must be a power of two */

struct guest_thread {
  uint64_t self;           /* 0x00 = own address, what Linux code expects at %fs:0 */
  uint64_t copied[5];      /* 0x08 copied from the console's record; 0x28 is the program's canary */
  uint64_t magic;          /* 0x30 GUEST_MAGIC: this thread has entered */
  uint64_t host_base;      /* 0x38 the console's own %fs base */
  int32_t guest_errno;     /* 0x40 Linux numbers */
  int32_t number;          /* 0x44 1, 2, 3 ... in order of entering */
  /* ---- core ---- */
  void* heap_private[2];   /* 0x48 mimalloc's per-thread pointers */
  void* block;             /* start of the allocation */
  void* exit_list;         /* __cxa_thread_atexit_impl */
  uint32_t ring_at;        /* the last import calls, for crash reports */
  uint32_t system_thread;  /* 1: entered from a callback, not started for the program */
  struct { uint32_t import, pad; void* caller; } ring[CALL_RING];
  /* ---- free for the areas ---- */
  void* threads_private[16];
  void* net_private[4];
  void* files_private[8];
  void* sdl_private[4];
  void* host_thread;       /* pthread_t, for core_watch.c */
  void* tls_block;         /* egl_tls.c: our own and the driver's thread variables */
};
_Static_assert(offsetof(struct guest_thread, copied[4]) == 0x28, "canary");
_Static_assert(offsetof(struct guest_thread, magic) == 0x30, "layout");
_Static_assert(offsetof(struct guest_thread, host_base) == 0x38, "layout");
_Static_assert(offsetof(struct guest_thread, guest_errno) == 0x40, "layout");

int guest_thread_enter_slow(int system_thread); /* 0, or -1 without memory */
void guest_thread_leave(void);

static inline int guest_thread_entered(void) {
  uint64_t magic;
  __asm__ volatile("movq %%fs:0x30, %0" : "=r"(magic));
  return magic == GUEST_MAGIC;
}
static inline void guest_thread_enter(void) {
  if (__builtin_expect(!guest_thread_entered(), 0)) (void)guest_thread_enter_slow(1);
}
/* Only on a thread that has entered; every import call has. */
static inline struct guest_thread* guest_self(void) {
  struct guest_thread* t;
  __asm__ volatile("movq %%fs:0, %0" : "=r"(t));
  return t;
}

/* ---- errno of the program ---- */
static inline void guest_set_errno(int linux_number) { guest_self()->guest_errno = linux_number; }
/* After a failed console call that set errno. Returns -1. */
static inline int guest_fail(void) { guest_set_errno(linux_errno(errno)); return -1; }
/* Passes a result through and translates errno when it is -1. */
static inline int64_t guest_result(int64_t r) { if (r == -1) guest_set_errno(linux_errno(errno)); return r; }
