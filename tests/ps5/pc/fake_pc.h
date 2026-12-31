/* Runs the console code of src/ps5 on the PC: the per-thread block is an ordinary
 * thread variable here instead of living at %fs. Used with gcc -include. */
#pragma once
#define _GNU_SOURCE
#define guest_self console_guest_self
#define guest_set_errno console_guest_set_errno
#define guest_fail console_guest_fail
#define guest_result console_guest_result
#define guest_thread_entered console_guest_thread_entered
#define guest_thread_enter console_guest_thread_enter
#include "guest_thread.h"
#undef guest_self
#undef guest_set_errno
#undef guest_fail
#undef guest_result
#undef guest_thread_entered
#undef guest_thread_enter
extern __thread struct guest_thread fake_thread;
static inline struct guest_thread* guest_self(void) { return &fake_thread; }
static inline int guest_thread_entered(void) { return 1; }
static inline void guest_thread_enter(void) {}
static inline void guest_set_errno(int n) { fake_thread.guest_errno = n; }
static inline int guest_fail(void) { fake_thread.guest_errno = errno; return -1; }
static inline int64_t guest_result(int64_t r) { if (r == -1) guest_fail(); return r; }
