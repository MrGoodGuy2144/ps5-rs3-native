/* Local copy until the core branch is merged; then src/ps5/core.h is used and this file can go. */
// SPDX-License-Identifier: GPL-3.0-or-later
/* What the core offers to the other areas. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include "guest_thread.h"

/* One line to /data/rs3-native/log.txt. core_log_sync() also waits until it is on
 * the drive: use it for lines that must survive a crash, not in busy code. */
void core_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void core_log_sync(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
_Noreturn void core_die(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void core_notify(const char* text);
/* Logs only the first call from each place in our code. */
#define CORE_LOG_ONCE(...) do { static int done_; if (!__atomic_exchange_n(&done_, 1, __ATOMIC_RELAXED)) core_log(__VA_ARGS__); } while (0)

/* The program's heap: memory from ps5_malloc may be freed by the program and back. */
void* ps5_malloc(size_t n);
void* ps5_calloc(size_t n, size_t size);
void* ps5_realloc(void* p, size_t n);
void ps5_free(void* p);
void* ps5_memalign(size_t align, size_t n);

/* Direct memory in chunks for this process: read+write, 64 KB aligned, zeroed. */
void* core_direct_alloc(size_t bytes, const char* what);

/* Address of an import as the program sees it (OWN and HOST functions), NULL if unknown.
 * For functions that hand out functions (dlsym, eglGetProcAddress). */
void* core_import(const char* name);
/* A new counted stub with the given name around `target`; use it for functions found at run time. */
void* core_stub(const char* name, void* target);

const char* core_getenv(const char* name); /* the program's environment */
int core_debug(void);                      /* extra logging asked for in env.txt: RS3N_DEBUG=1 */

/* Crash signals (console numbers: SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGSYS) belong to the core's crash report.
 * sigaction() for the program must remember its handler for them but not install it. */
int core_owns_signal(int console_signal);
/* The program called exit() or its main returned: runs the exit handlers, then ends the program. */
_Noreturn void ps5_exit(int status);
