// SPDX-License-Identifier: GPL-3.0-or-later
/* Name lookup against a small DNS server of our own on the loopback address: good answers, wrong
 * ones, none at all, and what happens when lookups fail again and again.
 * sources: -include tests/ps5/pc/fake_pc.h tests/ps5/pc/fake_pc.c tests/ps5/pc/fake_net.c src/ps5/threads_sync.c src/ps5/threads_time.c src/ps5/threads_thread.c src/ps5/threads_signal.c src/ps5/net_dns.c src/ps5/net_names.c */
#include <arpa/inet.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include "linux_net.h"
#include "net.h"
#include "threads.h"

extern struct dns_server fake_servers[2];
extern int fake_nservers, fake_lookups;
extern uint32_t fake_system_answer;
int ps5_getaddrinfo(const char*, const char*, const struct linux_addrinfo*, struct linux_addrinfo**);
void ps5_freeaddrinfo(struct linux_addrinfo*);

static int bad, asked, broken;
#define CHECK(c) do { if (!(c)) { printf("FAIL dns line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)

static int put(uint8_t* p, int at, int type, int ttl, const void* data, int n) {
  const uint8_t head[12] = {0xc0, 12, 0, (uint8_t)type, 0, 1, 0, 0, (uint8_t)(ttl >> 8), (uint8_t)ttl, 0, (uint8_t)n};
  memcpy(p + at, head, 12);
  memcpy(p + at + 12, data, (size_t)n);
  return at + 12 + n;
}
static void* server(void* p) { /* the first letter of the name says what to answer */
  int s = (int)(long)p;
  uint8_t q[512];
  struct sockaddr_in from;
  socklen_t n;
  for (;;) {
    n = sizeof from;
    int k = (int)recvfrom(s, q, sizeof q, 0, (struct sockaddr*)&from, &n), at = k;
    if (k < 17) return NULL;
    int count = 0, how = broken ? 't' : q[13];
    __atomic_fetch_add(&asked, 1, __ATOMIC_SEQ_CST);
    q[2] |= 0x80;
#define REPLY() do { q[6] = 0; q[7] = (uint8_t)count; sendto(s, q, (size_t)at, 0, (struct sockaddr*)&from, n); } while (0)
    if (how == 'g') { /* good: an alias, then two addresses; before it, answers that are not ours */
      ++q[1]; REPLY(); --q[1];
      q[14] ^= 1; REPLY(); q[14] ^= 1;
      at = put(q, at, 5, 300, "\1x\0", 3); at = put(q, at, 1, 300, "\300\0\2\1", 4); at = put(q, at, 1, 300, "\300\0\2\2", 4);
      count = 3;
      REPLY();
    } else if (how == 'n') { q[3] = 3; REPLY(); }  /* no such name */
    else if (how == 'e') { REPLY(); }              /* exists, but has no address */
    else if (how == 'c') { count = 200; at = put(q, at, 1, 1, "\1\2\3\4", 4); q[at++] = 0xc0; REPLY(); } /* cut off */
    else if (how == 's') { q[3] = 2; REPLY(); }    /* server trouble */
    /* 't': says nothing */
  }
}
static int ask(const char* name, int family, int flags, struct linux_addrinfo** r) {
  struct linux_addrinfo h = {.family = family, .socktype = LINUX_SOCK_STREAM, .flags = flags};
  *r = NULL;
  return ps5_getaddrinfo(name, "443", &h, r);
}
static uint32_t ip(struct linux_addrinfo* a) { return a && a->family == LINUX_AF_INET ? ntohl(((struct linux_sockaddr_in*)a->addr)->addr) : 0; }
static double seconds(int64_t from) { return (double)(clock_ns(LINUX_CLOCK_MONOTONIC) - from) / 1e9; }

int main(void) {
  struct sockaddr_in a = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
  socklen_t n = sizeof a;
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  if (bind(s, (struct sockaddr*)&a, sizeof a) || getsockname(s, (struct sockaddr*)&a, &n)) { puts("FAIL dns: no test server"); return 1; }
  fake_servers[0] = (struct dns_server){a.sin_addr.s_addr, ntohs(a.sin_port)};
  fake_nservers = 1;
  pthread_t t;
  pthread_create(&t, NULL, server, (void*)(long)s);

  uint8_t q[300];
  char longest[300];
  memset(longest, 'a', sizeof longest);
  longest[64] = 0;
  CHECK(dns_question(q, sizeof q, 0x1234, "ab.c") == 22 && !memcmp(q, "\x12\x34\1\0\0\1\0\0\0\0\0\0\2ab\1c\0\0\1\0\1", 22));
  CHECK(dns_question(q, sizeof q, 1, "ab.c.") == 22 && !dns_question(q, sizeof q, 1, "a..b") && !dns_question(q, sizeof q, 1, ".") && !dns_question(q, sizeof q, 1, "a b") && !dns_question(q, sizeof q, 1, longest));

  struct linux_addrinfo* r;
  CHECK(ask("good.test", LINUX_AF_INET, LINUX_AI_ADDRCONFIG, &r) == 0 && ip(r) == 0xc0000201 && r->next && ip(r->next) == 0xc0000202 && !r->next->next);
  ps5_freeaddrinfo(r);
  int before = asked;
  CHECK(ask("GOOD.test", LINUX_AF_UNSPEC, LINUX_AI_CANONNAME, &r) == 0 && ip(r) == 0xc0000201 && !strcmp(r->canonname, "GOOD.test") && asked == before); /* remembered */
  ps5_freeaddrinfo(r);
  CHECK(ask("good.test", LINUX_AF_INET6, LINUX_AI_V4MAPPED, &r) == 0 && r->family == LINUX_AF_INET6 && ((struct linux_sockaddr_in6*)r->addr)->addr[10] == 0xff && ((struct linux_sockaddr_in6*)r->addr)->addr[15] == 1);
  ps5_freeaddrinfo(r);
  CHECK(ask("good.test", LINUX_AF_INET6, 0, &r) == LINUX_EAI_NODATA && !r);
  CHECK(ask("empty.test", LINUX_AF_INET, 0, &r) == LINUX_EAI_NODATA);
  CHECK(ask("cut.test", LINUX_AF_INET, 0, &r) == 0 && ip(r) == 0x01020304);
  ps5_freeaddrinfo(r);
  CHECK(ask("a name", LINUX_AF_INET, 0, &r) == LINUX_EAI_NONAME && ask("", LINUX_AF_INET, 0, &r) == LINUX_EAI_NONAME);
  CHECK(ask("ps5", LINUX_AF_INET, 0, &r) == 0 && ip(r) == 0xc0000209);
  ps5_freeaddrinfo(r);

  int64_t from = clock_ns(LINUX_CLOCK_MONOTONIC);
  for (int i = 0; i < 3; ++i) CHECK(ask("nothing.test", LINUX_AF_INET, 0, &r) == LINUX_EAI_NONAME);
  CHECK(seconds(from) >= 3.9); /* the second and third wait: no endless fast loop */

  fake_system_answer = htonl(0xc0000263); /* our server is silent, but the system knows */
  CHECK(ask("trouble.test", LINUX_AF_INET, 0, &r) == 0 && ip(r) == 0xc0000263 && fake_lookups == 1);
  ps5_freeaddrinfo(r);
  fake_system_answer = 0;
  from = clock_ns(LINUX_CLOCK_MONOTONIC);
  CHECK(ask("servfail.test", LINUX_AF_INET, 0, &r) == LINUX_EAI_AGAIN && seconds(from) < 5);
  fake_nservers = 0;
  CHECK(ask("offline.test", LINUX_AF_INET, 0, &r) == LINUX_EAI_AGAIN);

  uint32_t out[8], ttl; /* random packets must do no harm */
  int qn = dns_question(q, sizeof q, 7, "good.test");
  unsigned seed = 1;
  for (int i = 0; i < 200000; ++i) {
    uint8_t p[96];
    int len = 12 + rand_r(&seed) % 85;
    for (int k = 0; k < len; ++k) p[k] = (uint8_t)rand_r(&seed);
    if (len > qn) { memcpy(p, q, (size_t)qn); p[2] |= 0x80; p[7] = 9; }
    int e = dns_answer(p, len, q, qn, out, 8, &ttl);
    if (e > 8 || e < -12) { CHECK(!"answer out of range"); break; }
  }
  if (!bad) puts("ok   ps5 dns (answers, memory, failures, 200000 random packets)");
  return bad;
}
