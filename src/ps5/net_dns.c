// SPDX-License-Identifier: GPL-3.0-or-later
/* A small DNS client for IPv4 addresses. It asks the console's configured
 * servers itself, because the system's resolver gives one address only and no
 * lifetime, and says little about why something failed. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "core.h"
#include "linux_net.h"
#include "net.h"
#include "threads.h"

int ps5_getentropy(void* buffer, size_t n);

int dns_question(uint8_t* p, int room, uint16_t id, const char* name) {
  size_t n = strlen(name);
  if (n && name[n - 1] == '.') --n;
  if (!n || n > 253 || room < (int)n + 18) return 0;
  const uint8_t head[12] = {(uint8_t)(id >> 8), (uint8_t)id, 1, 0, 0, 1}; /* recursion wanted, one question */
  memcpy(p, head, 12);
  int at = 12;
  for (size_t i = 0; i < n;) {
    size_t e = i;
    while (e < n && name[e] != '.') ++e;
    if (e == i || e - i > 63) return 0;
    p[at++] = (uint8_t)(e - i);
    for (; i < e; ++i) {
      if ((unsigned char)name[i] <= ' ' || (unsigned char)name[i] >= 127) return 0;
      p[at++] = (uint8_t)name[i];
    }
    if (++i == n) return 0; /* "a.." */
  }
  memcpy(p + at, "\0\0\1\0\1", 5); /* end of the name, type A, class IN */
  return at + 5;
}
/* Position after a name, or -1. */
static int skip_name(const uint8_t* p, int n, int at) {
  while (at < n) {
    if (p[at] == 0) return at + 1;
    if ((p[at] & 0xc0) == 0xc0) return at + 2 <= n ? at + 2 : -1;
    if (p[at] & 0xc0) return -1;
    at += p[at] + 1;
  }
  return -1;
}
static uint8_t lower(uint8_t c) { return c >= 'A' && c <= 'Z' ? c | 32 : c; }

int dns_answer(const uint8_t* p, int n, const uint8_t* q, int qn, uint32_t* out, int max, uint32_t* ttl) {
  if (n < qn || p[0] != q[0] || p[1] != q[1] || !(p[2] & 0x80) || p[4] || p[5] != 1) return 0;
  for (int i = 12; i < qn; ++i) if (lower(p[i]) != lower(q[i])) return 0; /* another question */
  int code = p[3] & 15, count = p[6] << 8 | p[7], at = qn, found = 0;
  if (code == 3) return LINUX_EAI_NONAME;
  if (code) return code == 2 ? LINUX_EAI_AGAIN : LINUX_EAI_FAIL;
  *ttl = 3600;
  while (count-- > 0) { /* aliases come first, the addresses of the last one after them */
    if ((at = skip_name(p, n, at)) < 0 || at + 10 > n) break;
    int type = p[at] << 8 | p[at + 1], class = p[at + 2] << 8 | p[at + 3], len = p[at + 8] << 8 | p[at + 9];
    uint32_t t = (uint32_t)p[at + 4] << 24 | (uint32_t)p[at + 5] << 16 | (uint32_t)p[at + 6] << 8 | p[at + 7];
    at += 10;
    if (at + len > n) break;
    if (t < *ttl) *ttl = t;
    if (type == 1 && class == 1 && len == 4 && found < max) memcpy(&out[found++], p + at, 4);
    at += len;
  }
  return found ? found : LINUX_EAI_NODATA;
}

int dns_lookup(const char* name, uint32_t* out, int max, uint32_t* ttl) {
  struct dns_server servers[2];
  uint8_t q[300], a[1500];
  uint16_t id;
  int ns = host_dns_servers(servers, 2), result = LINUX_EAI_AGAIN;
  if (ps5_getentropy(&id, sizeof id)) id = (uint16_t)host_tsc();
  int qn = dns_question(q, sizeof q, id, name);
  if (!qn) return LINUX_EAI_NONAME;
  if (ns <= 0) return LINUX_EAI_AGAIN;
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s < 0) { CORE_LOG_ONCE("name lookup: no socket (error %d)", errno); return LINUX_EAI_AGAIN; }
  for (int round = 0; round < 3 && result == LINUX_EAI_AGAIN; ++round) {
    int sent = 0, troubled = 0;
    for (int i = 0; i < ns; ++i) {
      struct sockaddr_in to;
      memset(&to, 0, sizeof to);
#ifndef __linux__
      to.sin_len = sizeof to;
#endif
      to.sin_family = AF_INET;
      to.sin_port = htons(servers[i].port);
      to.sin_addr.s_addr = servers[i].ip;
      sent += sendto(s, q, (size_t)qn, 0, (struct sockaddr*)&to, sizeof to) == qn;
    }
    int64_t end = clock_ns(LINUX_CLOCK_MONOTONIC) + (1 + round) * 1000000000ll;
    while (sent) {
      int64_t left = end - clock_ns(LINUX_CLOCK_MONOTONIC);
      struct pollfd w = {.fd = s, .events = POLLIN};
      if (left <= 0 || poll(&w, 1, (int)(left / 1000000) + 1) == 0) break;
      struct sockaddr_in from;
      socklen_t fl = sizeof from;
      ssize_t n = recvfrom(s, a, sizeof a, MSG_DONTWAIT, (struct sockaddr*)&from, &fl);
      if (n <= 0) { if (!n || errno == EINTR || errno == EAGAIN) continue; break; }
      int known = 0;
      for (int i = 0; i < ns; ++i) known |= from.sin_addr.s_addr == servers[i].ip && from.sin_port == htons(servers[i].port);
      int r = known ? dns_answer(a, (int)n, q, qn, out, max, ttl) : 0;
      if (!r) continue;
      if (r > 0 || r == LINUX_EAI_NONAME || r == LINUX_EAI_NODATA) { result = r; break; }
      if (++troubled >= sent) break; /* every server had trouble: ask again */
    }
    if (result == LINUX_EAI_AGAIN && (!sent || troubled >= sent)) {
      struct linux_timespec t = {0, 300000000};
      ps5_nanosleep(&t, NULL);
    }
  }
  close(s);
  return result;
}
