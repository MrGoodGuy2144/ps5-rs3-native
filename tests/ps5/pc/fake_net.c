/* The console's side of net.h for tests on the PC: servers are what a test sets here; nothing leaves the PC. */
#include <arpa/inet.h>
#include "linux_net.h"
#include "net.h"
struct dns_server fake_servers[2];
int fake_nservers, fake_lookups;
uint32_t fake_system_answer; /* 0 = the system finds nothing */
int host_dns_servers(struct dns_server* out, int max) {
  int n = fake_nservers < max ? fake_nservers : max;
  for (int i = 0; i < n; ++i) out[i] = fake_servers[i];
  return n;
}
int host_own_address(uint32_t* ip, uint32_t* mask) { *ip = htonl(0xc0000209); *mask = htonl(0xffffff00); return 1; }
int host_lookup(const char* name, uint32_t* out, int max) {
  (void)name;
  ++fake_lookups;
  if (!fake_system_answer || !max) return LINUX_EAI_AGAIN;
  *out = fake_system_answer;
  return 1;
}
