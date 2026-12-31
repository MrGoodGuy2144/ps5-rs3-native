/* Sockets, waiting, options, names. Only talks to itself over the loopback address. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>
#include "../check.h"

static long long now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static struct sockaddr_in loop(int port) {
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_port = htons(port);
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return a;
}
static int listener(int* port) {
  struct sockaddr_in a = loop(0);
  socklen_t n = sizeof a;
  int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), one = 1;
  if (s < 0 || setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, 4) || bind(s, (void*)&a, sizeof a) || listen(s, 50) || getsockname(s, (void*)&a, &n)) return -1;
  *port = ntohs(a.sin_port);
  return n == sizeof a && a.sin_family == AF_INET ? s : -1;
}
static int waiting(int s) { int n = -1; return ioctl(s, FIONREAD, &n) ? -1 : n; }
static int wait_for(int s, int bytes) { for (int i = 0; i < 2000 && waiting(s) != bytes; ++i) usleep(1000); return waiting(s) == bytes; }
static int poll1(int s, int events, int ms) { struct pollfd p = {s, events, 0}; int r = poll(&p, 1, ms); return r < 0 ? -1 : r ? p.revents : 0; }

static void pair(int* a, int* b) { /* a connected as the client does it */
  int port = 0, l = listener(&port);
  struct sockaddr_in to = loop(port), who;
  socklen_t n = sizeof who;
  CHECK("listen on a free port", l >= 0 && port);
  *a = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  int one = 1, big = 1048576, small = 8192;
  CHECK("the client's options", !setsockopt(*a, IPPROTO_TCP, TCP_NODELAY, &one, 4) && !setsockopt(*a, SOL_SOCKET, SO_RCVBUF, &big, 4) && !setsockopt(*a, SOL_SOCKET, SO_SNDBUF, &small, 4));
  CHECK("connect", !connect(*a, (void*)&to, sizeof to));
  *b = accept(l, (void*)&who, &n);
  struct sockaddr_in me, peer;
  socklen_t m = sizeof me, p = sizeof peer;
  CHECK("accept tells who", *b >= 0 && n == sizeof who && who.sin_family == AF_INET && who.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
  CHECK("getsockname and getpeername", !getsockname(*a, (void*)&me, &m) && !getpeername(*a, (void*)&peer, &p) && me.sin_port == who.sin_port && peer.sin_port == to.sin_port && peer.sin_family == AF_INET);
  uint16_t family = 0;
  socklen_t two = 2;
  CHECK("a short buffer gets the start and the full length", !getsockname(*a, (void*)&family, &two) && family == AF_INET && two == sizeof me);
  close(l);
}
static void streams(void) {
  int a, b;
  char buf[300];
  pair(&a, &b);
  CHECK("nothing waiting", waiting(b) == 0 && poll1(b, POLLIN, 0) == 0 && poll1(a, POLLOUT, 0) == POLLOUT);
  CHECK("send with MSG_NOSIGNAL", send(a, "hello", 5, MSG_NOSIGNAL) == 5);
  CHECK("poll says readable", poll1(b, POLLIN, 2000) == POLLIN);
  CHECK("FIONREAD counts", wait_for(b, 5));
  CHECK("peek leaves it", recv(b, buf, sizeof buf, MSG_PEEK) == 5 && waiting(b) == 5);
  CHECK("recv", recv(b, buf, sizeof buf, 0) == 5 && !memcmp(buf, "hello", 5) && waiting(b) == 0);
  CHECK("MSG_DONTWAIT", recv(b, buf, sizeof buf, MSG_DONTWAIT) == -1 && errno == EAGAIN);
  int on = 1;
  CHECK("FIONBIO", !ioctl(b, FIONBIO, &on) && recv(b, buf, sizeof buf, 0) == -1 && errno == EWOULDBLOCK);
  on = 0;
  CHECK("blocking again, with a time limit", !ioctl(b, FIONBIO, &on));
  struct timeval limit = {0, 50000}, back = {0, 0};
  socklen_t n = sizeof back;
  long long from = now();
  CHECK("SO_RCVTIMEO", !setsockopt(b, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit) && !getsockopt(b, SOL_SOCKET, SO_RCVTIMEO, &back, &n) && n == sizeof back && back.tv_sec == 0 && back.tv_usec >= 40000 && back.tv_usec <= 60000);
  CHECK("it runs out", recv(b, buf, sizeof buf, 0) == -1 && errno == EAGAIN && now() - from >= 35000000);

  static char block[200000];
  size_t sent = 0;
  while (sent < sizeof block) { /* more than one look of FIONREAD */
    ssize_t k = send(a, block + sent, sizeof block - sent, MSG_DONTWAIT);
    if (k <= 0) break;
    sent += (size_t)k;
  }
  CHECK("FIONREAD with much data", sent > 1000 && (wait_for(b, (int)sent) || waiting(b) > 1000));
  size_t got = 0;
  while (got < sent) { ssize_t k = recv(b, block, sizeof block, 0); if (k <= 0) break; got += (size_t)k; }
  CHECK("all of it arrives", got == sent);

  int type = 0, domain = 0, error = 5, alive = 0;
  n = 4; CHECK("SO_TYPE", !getsockopt(a, SOL_SOCKET, SO_TYPE, &type, &n) && type == SOCK_STREAM);
  n = 4; CHECK("SO_DOMAIN", !getsockopt(a, SOL_SOCKET, SO_DOMAIN, &domain, &n) && domain == AF_INET);
  n = 4; CHECK("SO_ERROR", !getsockopt(a, SOL_SOCKET, SO_ERROR, &error, &n) && error == 0);
  on = 1;
  n = 4; CHECK("SO_KEEPALIVE reads back as 1", !setsockopt(a, SOL_SOCKET, SO_KEEPALIVE, &on, 4) && !getsockopt(a, SOL_SOCKET, SO_KEEPALIVE, &alive, &n) && alive == 1);
  CHECK("an option that does not exist", setsockopt(a, SOL_SOCKET, 9999, &on, 4) == -1 && errno == ENOPROTOOPT);

  CHECK("shutdown is the end for the other side", !shutdown(a, SHUT_WR) && recv(b, buf, sizeof buf, 0) == 0 && (poll1(b, POLLIN, 1000) & POLLIN) && waiting(b) == 0);
  close(b);
  int r = 0;
  for (int i = 0; i < 100 && r >= 0; ++i) { r = (int)send(a, "x", 1, MSG_NOSIGNAL); usleep(1000); }
  CHECK("sending into a closed connection", r == -1 && (errno == EPIPE || errno == ECONNRESET));
  close(a);
  CHECK("a closed descriptor", send(a, "x", 1, MSG_NOSIGNAL) == -1 && errno == EBADF && (poll1(a, POLLIN, 0) & POLLNVAL));
}
static void nonblocking(void) {
  int port, l = listener(&port);
  struct sockaddr_in to = loop(port);
  int s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
  int r = connect(s, (void*)&to, sizeof to);
  CHECK("connect does not wait", r == 0 || errno == EINPROGRESS);
  int e = 1;
  socklen_t n = 4;
  CHECK("writable once connected", poll1(s, POLLOUT, 2000) == POLLOUT && !getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &n) && e == 0);
  CHECK("connected already", connect(s, (void*)&to, sizeof to) == 0 || errno == EISCONN);
  int c = accept4(l, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC);
  char b;
  CHECK("accept4 with SOCK_NONBLOCK", c >= 0 && recv(c, &b, 1, 0) == -1 && errno == EAGAIN);
  close(c);
  close(s);
  close(l);
  s = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0); /* nobody listens there any more */
  r = connect(s, (void*)&to, sizeof to);
  e = r ? errno : 0;
  if (e == EINPROGRESS) { poll1(s, POLLOUT, 2000); n = 4; getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &n); }
  CHECK("connection refused", e == ECONNREFUSED);
  close(s);
}
static void selecting(void) {
  int p[2];
  fd_set r, w;
  CHECK("socketpair", !socketpair(AF_UNIX, SOCK_STREAM, 0, p));
  struct timeval t = {0, 30000};
  FD_ZERO(&r);
  FD_SET(p[0], &r);
  int top = (p[0] > p[1] ? p[0] : p[1]) + 1;
  long long from = now();
  CHECK("select runs out", select(top, &r, NULL, NULL, &t) == 0 && now() - from >= 29000000 && !FD_ISSET(p[0], &r) && t.tv_sec == 0 && t.tv_usec == 0);
  send(p[1], "abc", 3, 0);
  t.tv_sec = 5;
  FD_ZERO(&r); FD_ZERO(&w);
  FD_SET(p[0], &r); FD_SET(p[1], &r); FD_SET(p[1], &w);
  CHECK("select finds two", select(top, &r, &w, NULL, &t) == 2 && FD_ISSET(p[0], &r) && !FD_ISSET(p[1], &r) && FD_ISSET(p[1], &w));
  CHECK("and tells the time left", t.tv_sec == 4);
  struct pollfd many[40];
  for (int i = 0; i < 40; ++i) { many[i].fd = i == 39 ? p[0] : -1; many[i].events = POLLIN | POLLOUT; }
  CHECK("poll with 40 entries", poll(many, 40, 1000) == 1 && many[39].revents == (POLLIN | POLLOUT) && many[0].revents == 0);
  close(p[1]);
  char b[8];
  CHECK("the other end is gone", recv(p[0], b, 8, 0) == 3 && recv(p[0], b, 8, 0) == 0 && (poll1(p[0], POLLIN, 1000) & POLLHUP));
  close(p[0]);
}
static void datagrams(void) {
  int a = socket(AF_INET, SOCK_DGRAM, 0), b = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
  struct sockaddr_in at = loop(0), from;
  socklen_t n = sizeof at;
  bind(b, (void*)&at, sizeof at);
  getsockname(b, (void*)&at, &n);
  char buf[64];
  CHECK("sendto", sendto(a, "one", 3, MSG_NOSIGNAL, (void*)&at, sizeof at) == 3 && sendto(a, "three", 5, 0, (void*)&at, sizeof at) == 5);
  CHECK("FIONREAD gives one datagram", wait_for(b, 3));
  n = sizeof from;
  CHECK("recvfrom", recvfrom(b, buf, sizeof buf, 0, (void*)&from, &n) == 3 && n == sizeof from && from.sin_family == AF_INET && from.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
  CHECK("the second one", recvfrom(b, buf, sizeof buf, 0, NULL, NULL) == 5);
  CHECK("reply", sendto(b, "ok", 2, 0, (void*)&from, n) == 2 && recv(a, buf, sizeof buf, 0) == 2);
  close(a);
  close(b);
  CHECK("an unknown family", socket(77, SOCK_STREAM, 0) == -1 && errno == EAFNOSUPPORT);
}
static int port_of(struct addrinfo* r) { return ntohs(((struct sockaddr_in*)r->ai_addr)->sin_port); }
static void names(void) {
  struct addrinfo h, *r = NULL;
  memset(&h, 0, sizeof h);
  h.ai_family = AF_INET;
  h.ai_socktype = SOCK_STREAM;
  h.ai_flags = AI_ADDRCONFIG; /* what the client asks */
  int e = getaddrinfo("localhost", "443", &h, &r);
  CHECK("localhost", !e && r->ai_family == AF_INET && r->ai_socktype == SOCK_STREAM && r->ai_protocol == IPPROTO_TCP && r->ai_addrlen == 16 && port_of(r) == 443 && ((struct sockaddr_in*)r->ai_addr)->sin_addr.s_addr == htonl(0x7f000001));
  if (!e) freeaddrinfo(r);
  h.ai_flags = AI_CANONNAME | AI_NUMERICHOST;
  h.ai_socktype = 0;
  e = getaddrinfo("192.0.2.7", "https", &h, &r);
  CHECK("a number and a service", !e && port_of(r) == 443 && r->ai_socktype == SOCK_STREAM && !strcmp(r->ai_canonname, "192.0.2.7"));
  if (!e) freeaddrinfo(r);
  h.ai_flags = AI_PASSIVE;
  h.ai_socktype = SOCK_DGRAM;
  e = getaddrinfo(NULL, "5000", &h, &r);
  CHECK("passive", !e && r->ai_protocol == IPPROTO_UDP && port_of(r) == 5000 && ((struct sockaddr_in*)r->ai_addr)->sin_addr.s_addr == 0 && !r->ai_next);
  if (!e) freeaddrinfo(r);
  h.ai_family = AF_INET6;
  h.ai_flags = 0;
  e = getaddrinfo("2001:db8::5", "80", &h, &r);
  struct sockaddr_in6* six = e ? NULL : (void*)r->ai_addr;
  CHECK("IPv6 number", !e && r->ai_family == AF_INET6 && r->ai_addrlen == 28 && six->sin6_family == AF_INET6 && six->sin6_port == htons(80) && six->sin6_addr.s6_addr[15] == 5);
  if (!e) freeaddrinfo(r);
  h.ai_family = AF_INET;
  h.ai_flags = AI_NUMERICHOST;
  CHECK("errors", getaddrinfo("no.number", "80", &h, &r) == EAI_NONAME && getaddrinfo(NULL, NULL, &h, &r) == EAI_NONAME && (h.ai_socktype = 99, getaddrinfo("127.0.0.1", "80", &h, &r)) == EAI_SOCKTYPE &&
                      (h.ai_socktype = 0, h.ai_family = 99, getaddrinfo("127.0.0.1", "80", &h, &r)) == EAI_FAMILY && !strcmp(gai_strerror(EAI_NONAME), "Name or service not known"));
  struct sockaddr_in a = loop(443);
  char host[64], port[16];
  CHECK("getnameinfo", !getnameinfo((void*)&a, sizeof a, host, sizeof host, port, sizeof port, NI_NUMERICHOST | NI_NUMERICSERV) && !strcmp(host, "127.0.0.1") && !strcmp(port, "443") &&
                           getnameinfo((void*)&a, sizeof a, host, 3, NULL, 0, NI_NUMERICHOST) == EAI_OVERFLOW);
  struct hostent* g = gethostbyname("127.0.0.1");
  CHECK("gethostbyname", g && g->h_addrtype == AF_INET && g->h_length == 4 && *(uint32_t*)g->h_addr_list[0] == htonl(0x7f000001) && !g->h_addr_list[1]);
  uint8_t raw[16];
  CHECK("inet_pton, inet_ntop, inet_ntoa", inet_pton(AF_INET6, "2001:db8::1", raw) == 1 && !strcmp(inet_ntop(AF_INET6, raw, host, sizeof host), "2001:db8::1") && inet_pton(AF_INET, "1.2.3", raw) == 0 &&
                                             inet_pton(99, "1", raw) == -1 && errno == EAFNOSUPPORT && !inet_ntop(AF_INET, raw, host, 3) && errno == ENOSPC && !strcmp(inet_ntoa(a.sin_addr), "127.0.0.1"));
  CHECK("host name", !gethostname(host, sizeof host) && *host);
  struct ifaddrs* list = NULL;
  int found = 0;
  CHECK("getifaddrs", !getifaddrs(&list) && list);
  for (struct ifaddrs* i = list; i; i = i->ifa_next)
    if ((i->ifa_flags & IFF_LOOPBACK) && (i->ifa_flags & IFF_UP) && i->ifa_addr && i->ifa_addr->sa_family == AF_INET && ((struct sockaddr_in*)i->ifa_addr)->sin_addr.s_addr == htonl(0x7f000001)) found = !strcmp(i->ifa_name, "lo");
  CHECK("with the loopback", found);
  freeifaddrs(list);
  CHECK("if_nametoindex", if_nametoindex("lo") == 1 && if_nametoindex("none0") == 0 && errno == ENODEV);
}

/* many connections at once */
static int busy_port, busy_bad;
static void* client(void* p) {
  for (int round = 0; round < 20; ++round) {
    struct sockaddr_in to = loop(busy_port);
    char out[1000], in[1000];
    memset(out, (int)(long)p + round, sizeof out);
    int s = socket(AF_INET, SOCK_STREAM, 0);
    size_t got = 0;
    if (connect(s, (void*)&to, sizeof to) || send(s, out, sizeof out, MSG_NOSIGNAL) != sizeof out) __sync_fetch_and_add(&busy_bad, 1);
    else while (got < sizeof in) { ssize_t k = recv(s, in + got, sizeof in - got, 0); if (k <= 0) break; got += (size_t)k; }
    if (got != sizeof in || memcmp(in, out, sizeof in)) __sync_fetch_and_add(&busy_bad, 1);
    close(s);
  }
  return NULL;
}
static void* echo(void* p) {
  int s = (int)(long)p;
  char b[512];
  ssize_t n;
  while ((n = recv(s, b, sizeof b, 0)) > 0) send(s, b, (size_t)n, MSG_NOSIGNAL);
  close(s);
  return NULL;
}
static void* server(void* p) {
  for (int i = 0; i < 16 * 20; ++i) {
    int s = accept((int)(long)p, NULL, NULL);
    pthread_t t;
    if (s >= 0 && !pthread_create(&t, NULL, echo, (void*)(long)s)) pthread_detach(t);
  }
  return NULL;
}
static void busy(void) {
  int l = listener(&busy_port);
  pthread_t t[16], sv;
  pthread_create(&sv, NULL, server, (void*)(long)l);
  for (long i = 0; i < 16; ++i) pthread_create(&t[i], NULL, client, (void*)i);
  for (int i = 0; i < 16; ++i) pthread_join(t[i], NULL);
  pthread_join(sv, NULL);
  close(l);
  CHECK("320 connections from 16 threads", !busy_bad);
}

int main(void) {
  streams();
  nonblocking();
  selecting();
  datagrams();
  names();
  busy();
  return CHECK_END();
}
