// SPDX-License-Identifier: GPL-3.0-or-later
/* The console's side of net.h: configured servers, own address, system resolver. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include "core.h"
#include "linux_net.h"
#include "net.h"

union ctl_info { char text[256]; uint8_t room[1024]; };
int sceNetCtlInit(void);
int sceNetCtlGetInfo(int code, union ctl_info* info);
int sceNetInit(void);
int sceNetPoolCreate(const char* name, int size, int flags);
int sceNetPoolDestroy(int pool);
int sceNetResolverCreate(const char* name, int pool, int flags);
int sceNetResolverStartNtoa(int resolver, const char* host, struct in_addr* address, int timeout_us, int retries, int flags);
int sceNetResolverDestroy(int resolver);
enum { CTL_IP = 14, CTL_NETMASK = 15, CTL_DNS1 = 17, CTL_DNS2 = 18 };

static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static void start(void) { /* they may be running already: then they say so, and that is fine */
  int a = sceNetInit(), b = sceNetCtlInit();
  if (a || b) core_log("network libraries: %#x %#x", (unsigned)a, (unsigned)b);
}
static uint32_t address(int code) { /* 0 = none */
  union ctl_info i;
  uint32_t ip = 0;
  memset(&i, 0, sizeof i);
  pthread_once(&g_once, start);
  if (sceNetCtlGetInfo(code, &i)) return 0;
  i.text[15] = 0;
  return inet_pton(AF_INET, i.text, &ip) == 1 ? ip : 0;
}
int host_dns_servers(struct dns_server* out, int max) {
  int n = 0;
  for (int code = CTL_DNS1; code <= CTL_DNS2 && n < max; ++code) {
    uint32_t ip = address(code);
    if (ip && !(n && out[0].ip == ip)) { out[n].ip = ip; out[n++].port = 53; }
  }
  if (!n) CORE_LOG_ONCE("the console names no DNS server");
  return n;
}
int host_own_address(uint32_t* ip, uint32_t* mask) {
  *ip = address(CTL_IP);
  *mask = address(CTL_NETMASK);
  if (!*mask) *mask = htonl(0xffffff00);
  return *ip != 0;
}
int host_lookup(const char* name, uint32_t* out, int max) {
  struct in_addr a;
  int r = LINUX_EAI_AGAIN;
  if (max < 1) return r;
  pthread_once(&g_once, start);
  int pool = sceNetPoolCreate("rs3n_dns", 16 * 1024, 0);
  if (pool < 0) { CORE_LOG_ONCE("system resolver: no pool (%#x)", (unsigned)pool); return r; }
  int id = sceNetResolverCreate("rs3n_dns", pool, 0);
  if (id >= 0) {
    int e = sceNetResolverStartNtoa(id, name, &a, 2000000, 1, 0);
    if (e < 0) CORE_LOG_ONCE("system resolver: %#x", (unsigned)e);
    else { out[0] = a.s_addr; r = 1; }
    sceNetResolverDestroy(id);
  }
  sceNetPoolDestroy(pool);
  return r;
}
