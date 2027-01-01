// SPDX-License-Identifier: GPL-3.0-or-later
/* Socket calls, select, poll and ioctl of the program. */
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
#include "core.h"
#include "net.h"
#include "net_convert.h"
#include "threads.h"

#ifndef __linux__
#include <netinet/tcp.h>
#include <sys/filio.h>
/* net_convert.h against the console's own headers */
#define IS(a, b) _Static_assert((a) == (b), #a)
IS(AF_INET6, 28); IS(SOL_SOCKET, 0xffff); IS(MSG_NOSIGNAL, 0x20000); IS(MSG_DONTWAIT, 0x80); IS(MSG_WAITALL, 0x40); IS(MSG_EOR, 8);
IS(MSG_TRUNC, 0x10); IS(MSG_CTRUNC, 0x20); IS(SO_REUSEADDR, 4); IS(SO_TYPE, 0x1008); IS(SO_ERROR, 0x1007); IS(SO_DONTROUTE, 0x10);
IS(SO_BROADCAST, 0x20); IS(SO_SNDBUF, 0x1001); IS(SO_RCVBUF, 0x1002); IS(SO_KEEPALIVE, 8); IS(SO_OOBINLINE, 0x100); IS(SO_LINGER, 0x80);
IS(SO_REUSEPORT, 0x200); IS(SO_RCVLOWAT, 0x1004); IS(SO_SNDLOWAT, 0x1003); IS(SO_RCVTIMEO, 0x1006); IS(SO_SNDTIMEO, 0x1005);
IS(SO_ACCEPTCONN, 2); IS(SO_PROTOCOL, 0x1016); IS(TCP_NODELAY, 1); IS(TCP_MAXSEG, 2); IS(TCP_NOPUSH, 4); IS(TCP_KEEPIDLE, 0x100);
IS(TCP_KEEPINTVL, 0x200); IS(TCP_KEEPCNT, 0x400); IS(IP_TOS, 3); IS(IP_TTL, 4); IS(IP_HDRINCL, 2); IS(IP_MULTICAST_IF, 9);
IS(IP_MULTICAST_TTL, 10); IS(IP_MULTICAST_LOOP, 11); IS(IP_ADD_MEMBERSHIP, 12); IS(IP_DROP_MEMBERSHIP, 13); IS(IPV6_UNICAST_HOPS, 4);
IS(IPV6_MULTICAST_IF, 9); IS(IPV6_MULTICAST_HOPS, 10); IS(IPV6_MULTICAST_LOOP, 11); IS(IPV6_V6ONLY, 27); IS(POLLWRBAND, 0x100);
IS(POLLRDNORM, 0x40); IS(POLLRDBAND, 0x80); IS(POLLHUP, 0x10); IS(POLLNVAL, 0x20); IS(FD_SETSIZE, 1024); IS(sizeof(fd_set), 128);
IS(sizeof(struct sockaddr_in6), 28); IS(offsetof(struct sockaddr_in6, sin6_scope_id), 24); IS(offsetof(struct sockaddr_in6, sin6_addr), 8);
#define CONSOLE_SO_NBIO 0x1200 /* the console's own option for non-blocking sockets */
#endif

static int fail(int e) { guest_set_errno(e); return -1; }

/* ---- helpers, also for the files area ---- */
int is_socket(int fd) {
  int e = errno, type;
  socklen_t n = sizeof type;
  int r = !getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &n);
  errno = e;
  return r;
}
int net_set_nonblock(int fd, int on) {
  on = on != 0;
#ifndef __linux__
  if (!setsockopt(fd, SOL_SOCKET, CONSOLE_SO_NBIO, &on, sizeof on)) return 0;
#endif
  int f = fcntl(fd, F_GETFL, 0);
  return f < 0 ? -1 : fcntl(fd, F_SETFL, on ? f | O_NONBLOCK : f & ~O_NONBLOCK) < 0 ? -1 : 0;
}
int net_get_nonblock(int fd) {
#ifndef __linux__
  int on = 0;
  socklen_t n = sizeof on;
  if (!getsockopt(fd, SOL_SOCKET, CONSOLE_SO_NBIO, &on, &n)) return on != 0;
#endif
  int f = fcntl(fd, F_GETFL, 0);
  return f < 0 ? -1 : (f & O_NONBLOCK) != 0;
}
/* Settings of a new socket. set_mode: also say so when it shall block. CLOEXEC: nothing is ever executed here. */
static int prepare(int s, int nonblock, int set_mode) {
#ifndef __linux__
  int on = 1;
  (void)setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on); /* a broken connection must never end the app */
#endif
  if ((nonblock || set_mode) && net_set_nonblock(s, nonblock)) { int e = linux_errno(errno); close(s); return fail(e); }
  return s;
}

/* ---- sockets ---- */
int ps5_socket(int family, int type, int protocol) {
  int f = family_to_console(family);
  if (f <= 0) return fail(LINUX_EAFNOSUPPORT);
  if (type & ~(15 | LINUX_SOCK_NONBLOCK | LINUX_SOCK_CLOEXEC)) return fail(LINUX_EINVAL);
  int s = socket(f, type & 15, protocol);
  return s < 0 ? guest_fail() : prepare(s, type & LINUX_SOCK_NONBLOCK, 0);
}
int ps5_socketpair(int family, int type, int protocol, int* out) {
  if (family != LINUX_AF_UNIX) return fail(LINUX_EOPNOTSUPP);
  if (socketpair(AF_UNIX, type & 15, protocol, out)) return guest_fail();
  for (int i = 0; i < 2; ++i)
    if (prepare(out[i], type & LINUX_SOCK_NONBLOCK, 0) < 0) { close(out[!i]); return -1; }
  return 0;
}
int ps5_bind(int s, const void* a, uint32_t n) {
  uint8_t b[ADDR_MAX];
  uint32_t len = address_to_console(a, n, b);
  return len ? (int)guest_result(bind(s, (struct sockaddr*)b, len)) : fail(LINUX_EINVAL);
}
int ps5_connect(int s, const void* a, uint32_t n) {
  uint8_t b[ADDR_MAX];
  uint32_t len = address_to_console(a, n, b);
  if (!len) return fail(LINUX_EAFNOSUPPORT);
  int r = (int)guest_result(connect(s, (struct sockaddr*)b, len));
  net_log_connect(s, a, n, r ? guest_self()->guest_errno : 0);
  return r;
}
int ps5_listen(int s, int n) { return (int)guest_result(listen(s, n)); }
int ps5_shutdown(int s, int how) { return (int)guest_result(shutdown(s, how)); }

static void give(const uint8_t* b, socklen_t n, void* a, uint32_t* room) { if (a && room) address_from_console(b, n, a, room); }
int ps5_accept4(int s, void* a, uint32_t* n, int flags) {
  uint8_t b[ADDR_MAX];
  socklen_t len = sizeof b;
  if (flags & ~(LINUX_SOCK_NONBLOCK | LINUX_SOCK_CLOEXEC)) return fail(LINUX_EINVAL);
  int c = accept(s, (struct sockaddr*)b, &len);
  if (c < 0) return guest_fail();
  give(b, len, a, n);
  return prepare(c, flags & LINUX_SOCK_NONBLOCK, 1); /* BSD hands down the listener's mode, Linux does not */
}
int ps5_accept(int s, void* a, uint32_t* n) { return ps5_accept4(s, a, n, 0); }
int ps5_getsockname(int s, void* a, uint32_t* n) {
  uint8_t b[ADDR_MAX];
  socklen_t len = sizeof b;
  if (getsockname(s, (struct sockaddr*)b, &len)) return guest_fail();
  give(b, len, a, n);
  return 0;
}
int ps5_getpeername(int s, void* a, uint32_t* n) {
  uint8_t b[ADDR_MAX];
  socklen_t len = sizeof b;
  if (getpeername(s, (struct sockaddr*)b, &len)) return guest_fail();
  give(b, len, a, n);
  return 0;
}

int64_t ps5_sendto(int s, const void* data, size_t n, int flags, const void* to, uint32_t to_n) {
  uint8_t b[ADDR_MAX];
  int f = msg_flags_to_console(flags);
  uint32_t len = to ? address_to_console(to, to_n, b) : 0;
  if (f < 0) { CORE_LOG_ONCE("send flags %#x refused", flags); return fail(LINUX_EOPNOTSUPP); }
  if (to && !len) return fail(LINUX_EINVAL);
  int64_t r = guest_result(to ? sendto(s, data, n, f, (struct sockaddr*)b, len) : send(s, data, n, f));
  net_log_data(s, 1, r, r < 0 ? guest_self()->guest_errno : 0);
  return r;
}
int64_t ps5_send(int s, const void* data, size_t n, int flags) { return ps5_sendto(s, data, n, flags, NULL, 0); }
int64_t ps5_recvfrom(int s, void* data, size_t n, int flags, void* from, uint32_t* from_n) {
  uint8_t b[ADDR_MAX];
  socklen_t len = sizeof b;
  int f = msg_flags_to_console(flags & ~LINUX_MSG_NOSIGNAL);
  /* MSG_TRUNC here asks for the real length of a datagram; the console cannot do that. */
  if (f < 0 || (flags & 0x20)) { CORE_LOG_ONCE("recv flags %#x refused", flags); return fail(LINUX_EOPNOTSUPP); }
  int64_t r = from ? recvfrom(s, data, n, f, (struct sockaddr*)b, &len) : recv(s, data, n, f);
  if (r < 0) { guest_fail(); net_log_data(s, 0, -1, guest_self()->guest_errno); return -1; }
  if (n) net_log_data(s, 0, flags & 2 /* peek */ ? 1 : r, 0);
  if (from) give(b, len, from, from_n);
  return r;
}
int64_t ps5_recv(int s, void* data, size_t n, int flags) { return ps5_recvfrom(s, data, n, flags, NULL, NULL); }

/* ---- options ---- */
int ps5_setsockopt(int s, int level, int name, const void* value, uint32_t n) {
  struct option o = option_to_console(level, name);
  if (o.name < 0) { CORE_LOG_ONCE("socket option %d of level %d refused", name, level); return fail(LINUX_ENOPROTOOPT); }
  if (!setsockopt(s, o.level, o.name, value, n)) return 0;
  if (level == LINUX_SOL_SOCKET && (name == 7 || name == 8) && n >= 4 && errno == ENOBUFS)
    /* A buffer larger than the system allows: Linux takes the largest possible one. */
    for (int size = *(const int*)value / 2; size >= 4096; size /= 2)
      if (!setsockopt(s, o.level, o.name, &size, sizeof size)) return 0;
  return guest_fail();
}
int ps5_getsockopt(int s, int level, int name, void* value, uint32_t* n) {
  struct option o = option_to_console(level, name);
  if (level == LINUX_SOL_SOCKET && name == LINUX_SO_DOMAIN && *n >= 4) {
    uint8_t a[ADDR_MAX];
    uint32_t len = sizeof a;
    if (ps5_getsockname(s, a, &len)) return -1;
    *(int*)value = *(uint16_t*)a;
    *n = 4;
    return 0;
  }
  if (o.name < 0) { CORE_LOG_ONCE("socket option %d of level %d refused", name, level); return fail(LINUX_ENOPROTOOPT); }
  socklen_t len = *n;
  if (getsockopt(s, o.level, o.name, value, &len)) return guest_fail();
  *n = len;
  if (level != LINUX_SOL_SOCKET || len < 4) return 0;
  if (name == LINUX_SO_ERROR) *(int*)value = linux_errno(*(int*)value);
  /* BSD answers yes/no options with the option's own bit. */
  if (name == 2 || name == 5 || name == 6 || name == 9 || name == 10 || name == 15 || name == 30) *(int*)value = *(int*)value != 0;
  return 0;
}

/* ---- waiting ---- */
int ps5_poll(struct linux_pollfd* p, uint64_t n, int ms) {
  struct pollfd few[32], *h = few;
  if (n > 65536) return fail(LINUX_EINVAL);
  if (n > 32 && !(h = ps5_malloc(n * sizeof *h))) return fail(LINUX_ENOMEM);
  for (uint64_t i = 0; i < n; ++i) { h[i].fd = p[i].fd; h[i].events = (short)poll_to_console(p[i].events); h[i].revents = 0; }
  int r = poll(h, (nfds_t)n, ms);
  if (r < 0) guest_fail();
  else for (uint64_t i = 0; i < n; ++i) p[i].revents = (int16_t)poll_from_console(h[i].revents, p[i].events);
  if (h != few) ps5_free(h);
  return r;
}
/* The sets have the same layout. Linux also writes back the time that was left. */
int ps5_select(int n, struct linux_fd_set* r, struct linux_fd_set* w, struct linux_fd_set* x, struct linux_timeval* t) {
  if (n < 0 || n > LINUX_FD_SETSIZE || (t && (t->tv_sec < 0 || t->tv_usec < 0))) return fail(LINUX_EINVAL);
  if (!t) return (int)guest_result(select(n, (fd_set*)r, (fd_set*)w, (fd_set*)x, NULL));
  int64_t seconds = t->tv_sec + t->tv_usec / 1000000;
  struct timeval h = {.tv_sec = seconds > 100000000 ? 100000000 : seconds, .tv_usec = t->tv_usec % 1000000};
  int64_t end = clock_ns(LINUX_CLOCK_MONOTONIC) + h.tv_sec * 1000000000ll + h.tv_usec * 1000ll;
  int k = select(n, (fd_set*)r, (fd_set*)w, (fd_set*)x, &h);
  if (k < 0) guest_fail();
  int64_t left = k ? end - clock_ns(LINUX_CLOCK_MONOTONIC) : 0;
  if (left < 0) left = 0;
  t->tv_sec = left / 1000000000;
  t->tv_usec = left % 1000000000 / 1000;
  return k;
}
long ps5___fdelt_chk(long fd) {
  if (fd < 0 || fd >= LINUX_FD_SETSIZE) core_die("descriptor %ld does not fit into an fd_set", fd);
  return fd / 64;
}

/* ---- ioctl ---- */
/* Bytes waiting in a socket. The console refuses FIONREAD, so look at them without taking
 * them: every piece goes into the same small buffer that nobody reads. */
static int waiting_bytes(int s) {
  enum { PIECE = 4096, FEW = 16, MANY = 256 };
  static char bin[PIECE];
  struct iovec v[MANY];
  for (int count = FEW;; count = MANY) {
    for (int i = 0; i < count; ++i) { v[i].iov_base = bin; v[i].iov_len = PIECE; }
    struct msghdr m;
    memset(&m, 0, sizeof m);
    m.msg_iov = v;
    m.msg_iovlen = count;
    ssize_t n = recvmsg(s, &m, MSG_PEEK | MSG_DONTWAIT);
    if (n < 0) return 0; /* nothing there, or the connection broke: recv will tell */
    if (n < FEW * PIECE || count == MANY) return (int)n;
  }
}
int ps5_ioctl(int fd, uint64_t request, void* arg) {
  int on;
  switch (request) {
    case LINUX_FIONREAD:
      if (is_socket(fd)) { *(int*)arg = waiting_bytes(fd); net_log_look(fd); return 0; }
      return (int)guest_result(ioctl(fd, FIONREAD, arg));
    case LINUX_FIONBIO:
      on = *(int*)arg;
      return net_set_nonblock(fd, on) ? guest_fail() : 0;
    case LINUX_FIOCLEX: case LINUX_FIONCLEX: /* nothing is ever executed */
      return is_socket(fd) || fcntl(fd, F_GETFD, 0) >= 0 ? 0 : guest_fail();
  }
  if ((request & 0xff00) != 0x5400) CORE_LOG_ONCE("ioctl %#llx refused", (unsigned long long)request);
  return fail(LINUX_ENOTTY); /* 0x54xx are questions to terminals; there is none */
}
