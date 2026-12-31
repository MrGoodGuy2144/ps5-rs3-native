// SPDX-License-Identifier: GPL-3.0-or-later
/* Shared between the core*.c files only. */
#pragma once
#include "core.h"
#define GUEST_DIR "/data/rs3-native"

void core_log_open(void);
void core_flush(void);

/* How a program ended. The first report counts; the calling thread never returns. */
enum { ENDED_NORMAL, ENDED_STOPPED, ENDED_CRASHED };
_Noreturn void core_program_ended(int how, int status);

void core_crash_handlers(void);                 /* for the calling process; again after the program changed them */
void core_run_exit_handlers(void);              /* atexit list, then destructors of the images */
void core_run_thread_exit(struct guest_thread* t); /* C++ thread_local destructors */
void core_memory_open(void);
const char* core_program_path(void);
/* Loads and runs one Linux program; the caller must not be one of its threads.
 * Returns how it ended. limit_s = 0: no time limit. */
int core_program_run(const char* path, int argc, char** argv, char** envp, const char* const* libs, int nlibs, int limit_s, int* status);
