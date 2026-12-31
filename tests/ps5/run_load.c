/* tests/progs/t_load.c, but with the console's implementation instead of glibc's.
 * sources: -include tests/ps5/pc/fake_pc.h tests/ps5/pc/fake_pc.c src/ps5/threads_sync.c src/ps5/threads_time.c src/ps5/threads_thread.c src/ps5/threads_signal.c */
#pragma GCC diagnostic ignored "-Wcast-function-type"
#define CHECK_QUIET "t_load"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wunused-variable"
#include "pc/all_headers.h"
#include "pc/rename_threads.h"
#include "../progs/t_load.c"
