// SPDX-License-Identifier: GPL-3.0-or-later
/* With RS3N_DEBUG=1: who the program talks to, how many bytes, and errors. Never what is said. */
#include <stdio.h>
#include <string.h>
#include "core.h"
#include "net.h"

enum { MOST = 1024 };
static struct { uint8_t ip[4]; uint16_t port; uint8_t open; int error; uint64_t sent, received, looks; } g_s[MOST];

static int known(int fd) { return (unsigned)fd < MOST && __atomic_load_n(&g_s[fd].open, __ATOMIC_ACQUIRE); }
/* `a` is the program's (Linux) address. result: 0 or its error number. */
void net_log_connect(int fd, const void* a, uint32_t n, int result) {
  const uint8_t* b = a;
  if (!core_debug() || (unsigned)fd >= MOST || n < 8 || b[0] != 2 || b[1]) return;
  memset(&g_s[fd], 0, sizeof g_s[fd]);
  memcpy(g_s[fd].ip, b + 4, 4);
  g_s[fd].port = (uint16_t)(b[2] << 8 | b[3]);
  __atomic_store_n(&g_s[fd].open, 1, __ATOMIC_RELEASE);
  core_log("net: socket %d to %d.%d.%d.%d port %d, error %d", fd, b[4], b[5], b[6], b[7], g_s[fd].port, result);
}
/* n: bytes or -1; error: the program's error number. 11 (try again) is normal. */
void net_log_data(int fd, int sending, int64_t n, int error) {
  if (!known(fd)) return;
  if (n > 0) __atomic_add_fetch(sending ? &g_s[fd].sent : &g_s[fd].received, (uint64_t)n, __ATOMIC_RELAXED);
  else if (n < 0 && error != 11 && g_s[fd].error != error) { g_s[fd].error = error; core_log("net: socket %d %s error %d", fd, sending ? "send" : "receive", error); }
  else if (!n && !sending && g_s[fd].error != -1) { g_s[fd].error = -1; core_log("net: socket %d closed by the server", fd); }
}
void net_log_look(int fd) { if (known(fd)) __atomic_add_fetch(&g_s[fd].looks, 1, __ATOMIC_RELAXED); }
static void show(int fd, const char* what) {
  core_log("net: socket %d port %d %s: sent %llu, received %llu, looked %llu times", fd, g_s[fd].port, what,
           (unsigned long long)g_s[fd].sent, (unsigned long long)g_s[fd].received, (unsigned long long)g_s[fd].looks);
}
void net_log_close(int fd) { if (known(fd)) { show(fd, "closed"); __atomic_store_n(&g_s[fd].open, 0, __ATOMIC_RELEASE); } }
void net_log_all(void) { for (int i = 0; i < MOST; ++i) if (known(i)) show(i, "open"); }
