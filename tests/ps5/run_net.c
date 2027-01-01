/* tests/progs/t_net.c, but with the console's implementation instead of glibc's.
 * sources: -include tests/ps5/pc/fake_pc.h tests/ps5/pc/fake_pc.c tests/ps5/pc/fake_net.c src/ps5/threads_sync.c src/ps5/threads_time.c src/ps5/threads_thread.c src/ps5/threads_signal.c src/ps5/net_dns.c src/ps5/net_names.c src/ps5/net_socket.c src/ps5/net_log.c */
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define CHECK_QUIET "t_net"
#include "pc/all_headers.h"
#include "pc/rename_threads.h"
#include "pc/rename_net.h"
#include "../progs/t_net.c"
