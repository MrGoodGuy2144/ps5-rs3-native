// SPDX-License-Identifier: GPL-3.0-or-later
/* Shared between the core*.c files only. */
#pragma once
#include "core.h"
#define GUEST_DIR "/data/rs3-native"
#define ASSETS "/app0/assets" /* what the app brings along, see scripts/assets.sh */

void core_log_open(int go_on); /* go_on: add to the log of the last run */
extern int g_note_calls;
/* core_watch.c: reports of a program that hangs */
void core_watch_add(struct guest_thread* t);
void core_watch_remove(struct guest_thread* t);
void core_watch_start(void);
int core_read_word(uint64_t at, uint64_t* out); /* 0 if nothing is mapped there */
void core_calls_open(const char* path); /* NULL: stop noting */
void core_calls_note(const char* name, const char* image, unsigned long off);
void core_flush(void);

/* How a program ended. The first report counts; the calling thread never returns. */
enum { ENDED_NORMAL, ENDED_STOPPED, ENDED_CRASHED };
_Noreturn void core_program_ended(int how, int status);

void core_crash_handlers(void);                 /* for the calling process; again after the program changed them */
void core_run_exit_handlers(void);              /* atexit list, then destructors of the images */
void core_exit_reset(void);                     /* before a program starts */
void core_run_thread_exit(struct guest_thread* t); /* C++ thread_local destructors */
void core_memory_open(void);
/* Direct memory with its old contents; align up to 2 MB at least. NULL without memory. */
void* core_direct_map(size_t bytes, size_t align, const char* what);
/* Memory of the graphics driver, which takes it from the system itself: bytes > 0 before taking, < 0 after giving back.
 * Returns -1 over its limit. */
int core_direct_driver(int64_t bytes);
void core_direct_numbers(size_t* ours, size_t* driver, size_t* all);
int core_heap_owns(const void* p); /* 1: from ps5_malloc and friends */
int core_direct_unmap(void* base, size_t bytes); /* only a whole block from core_direct_map */
void core_counts_start(void);
int core_layout(int layout); /* core_watch.c */
void core_latency(void);
int core_direct_block(int i, const uint8_t** base, size_t* size, const char** what); /* 0: no more */
int core_direct_hold(const void* p, size_t bytes); /* 1: these bytes stay readable until core_direct_release() */
void core_direct_release(void);
void core_heap_thread_done(void);
const char* core_program_path(void);
/* Loads and runs one Linux program; the caller must not be one of its threads.
 * Returns how it ended. limit_s = 0: no time limit. */
int core_program_run(const char* path, int argc, char** argv, char** envp, const char* const* libs, int nlibs, int limit_s, int* status);
int core_selftest(void); /* 0 = everything right */
int core_protect(void* p, size_t size, int prot); /* 1 read, 2 write, 4 execute; whole 16 KB pages */

/* On the PC (tests) the thread's block is an ordinary thread variable. */
#ifdef __linux__
extern _Thread_local struct guest_thread test_guest_thread;
#define SELF() (&test_guest_thread)
#define ENTER() (void)0
#else
#define SELF() guest_self()
#define ENTER() guest_thread_enter()
#endif
#define SELF_ERRNO(e) (void)(SELF()->guest_errno = (e))
void egl_thread_ends(void); /* egl.c: lets go of the thread's OpenGL context */
