// SPDX-License-Identifier: GPL-3.0-or-later
/* linux_net.h against the real headers, and the translation to the console's numbers.
 * sources: -DCONSOLE_NUMBERS */
#define _GNU_SOURCE
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#include "net_convert.h"
#define SAME(a, b) _Static_assert((long)(a) == (long)(b), #a " / " #b)
#define FIELD(mine, m, real, r) SAME(offsetof(struct mine, m), offsetof(struct real, r))
SAME(LINUX_AF_INET6, AF_INET6); SAME(LINUX_SOCK_NONBLOCK, SOCK_NONBLOCK); SAME(LINUX_SOCK_CLOEXEC, SOCK_CLOEXEC); SAME(LINUX_SOL_SOCKET, SOL_SOCKET);
SAME(LINUX_SO_ERROR, SO_ERROR); SAME(LINUX_SO_DOMAIN, SO_DOMAIN); SAME(LINUX_MSG_NOSIGNAL, MSG_NOSIGNAL); SAME(LINUX_POLLRDHUP, POLLRDHUP);
SAME(LINUX_FIONREAD, FIONREAD); SAME(LINUX_FIONBIO, FIONBIO); SAME(LINUX_FIOCLEX, FIOCLEX); SAME(LINUX_FIONCLEX, FIONCLEX); SAME(LINUX_FD_SETSIZE, FD_SETSIZE);
SAME(LINUX_AI_PASSIVE, AI_PASSIVE); SAME(LINUX_AI_CANONNAME, AI_CANONNAME); SAME(LINUX_AI_NUMERICHOST, AI_NUMERICHOST); SAME(LINUX_AI_V4MAPPED, AI_V4MAPPED);
SAME(LINUX_AI_ALL, AI_ALL); SAME(LINUX_AI_ADDRCONFIG, AI_ADDRCONFIG); SAME(LINUX_AI_NUMERICSERV, AI_NUMERICSERV);
SAME(LINUX_EAI_BADFLAGS, EAI_BADFLAGS); SAME(LINUX_EAI_NONAME, EAI_NONAME); SAME(LINUX_EAI_AGAIN, EAI_AGAIN); SAME(LINUX_EAI_FAIL, EAI_FAIL); SAME(LINUX_EAI_NODATA, EAI_NODATA);
SAME(LINUX_EAI_FAMILY, EAI_FAMILY); SAME(LINUX_EAI_SOCKTYPE, EAI_SOCKTYPE); SAME(LINUX_EAI_SERVICE, EAI_SERVICE); SAME(LINUX_EAI_ADDRFAMILY, EAI_ADDRFAMILY);
SAME(LINUX_EAI_MEMORY, EAI_MEMORY); SAME(LINUX_EAI_SYSTEM, EAI_SYSTEM); SAME(LINUX_EAI_OVERFLOW, EAI_OVERFLOW);
SAME(LINUX_NI_NUMERICHOST, NI_NUMERICHOST); SAME(LINUX_NI_NUMERICSERV, NI_NUMERICSERV); SAME(LINUX_NI_NAMEREQD, NI_NAMEREQD); SAME(LINUX_NI_DGRAM, NI_DGRAM);
SAME(LINUX_IFF_UP, IFF_UP); SAME(LINUX_IFF_BROADCAST, IFF_BROADCAST); SAME(LINUX_IFF_LOOPBACK, IFF_LOOPBACK); SAME(LINUX_IFF_RUNNING, IFF_RUNNING); SAME(LINUX_IFF_MULTICAST, IFF_MULTICAST);
SAME(sizeof(struct linux_sockaddr_in), sizeof(struct sockaddr_in)); SAME(sizeof(struct linux_sockaddr_in6), sizeof(struct sockaddr_in6));
FIELD(linux_sockaddr_in6, addr, sockaddr_in6, sin6_addr); FIELD(linux_sockaddr_in6, scope, sockaddr_in6, sin6_scope_id);
SAME(sizeof(struct linux_addrinfo), sizeof(struct addrinfo)); FIELD(linux_addrinfo, addrlen, addrinfo, ai_addrlen); FIELD(linux_addrinfo, addr, addrinfo, ai_addr);
FIELD(linux_addrinfo, canonname, addrinfo, ai_canonname); FIELD(linux_addrinfo, next, addrinfo, ai_next); FIELD(linux_addrinfo, protocol, addrinfo, ai_protocol);
SAME(sizeof(struct linux_hostent), sizeof(struct hostent)); FIELD(linux_hostent, addr_list, hostent, h_addr_list); FIELD(linux_hostent, length, hostent, h_length);
SAME(sizeof(struct linux_ifaddrs), sizeof(struct ifaddrs)); FIELD(linux_ifaddrs, flags, ifaddrs, ifa_flags); FIELD(linux_ifaddrs, broadcast, ifaddrs, ifa_broadaddr); FIELD(linux_ifaddrs, data, ifaddrs, ifa_data);
SAME(sizeof(struct linux_pollfd), sizeof(struct pollfd)); FIELD(linux_pollfd, revents, pollfd, revents); SAME(sizeof(struct linux_fd_set), sizeof(fd_set));

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL abi_net line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
static int opt(int level, int name) { return option_to_console(level, name).name; }
int main(void) {
  CHECK(family_to_console(AF_INET6) == 28 && family_from_console(28) == AF_INET6 && family_to_console(AF_INET) == 2 && family_to_console(AF_NETLINK) == -1);
  CHECK(msg_flags_to_console(MSG_NOSIGNAL) == 0x20000 && msg_flags_to_console(MSG_DONTWAIT | MSG_PEEK) == 0x82 && msg_flags_to_console(MSG_WAITALL) == 0x40);
  CHECK(msg_flags_to_console(MSG_MORE) == 0 && msg_flags_to_console(MSG_EOR) == 8 && msg_flags_to_console(MSG_ERRQUEUE) == -1 && msg_flags_to_console(MSG_FASTOPEN) == -1);
  CHECK(option_to_console(SOL_SOCKET, SO_ERROR).level == 0xffff && opt(SOL_SOCKET, SO_ERROR) == 0x1007 && opt(SOL_SOCKET, SO_TYPE) == 0x1008);
  CHECK(opt(SOL_SOCKET, SO_REUSEADDR) == 4 && opt(SOL_SOCKET, SO_DONTROUTE) == 0x10 && opt(SOL_SOCKET, SO_BROADCAST) == 0x20 && opt(SOL_SOCKET, SO_SNDBUF) == 0x1001);
  CHECK(opt(SOL_SOCKET, SO_RCVBUF) == 0x1002 && opt(SOL_SOCKET, SO_KEEPALIVE) == 8 && opt(SOL_SOCKET, SO_OOBINLINE) == 0x100 && opt(SOL_SOCKET, SO_LINGER) == 0x80);
  CHECK(opt(SOL_SOCKET, SO_REUSEPORT) == 0x200 && opt(SOL_SOCKET, SO_RCVLOWAT) == 0x1004 && opt(SOL_SOCKET, SO_SNDLOWAT) == 0x1003 && opt(SOL_SOCKET, SO_RCVTIMEO) == 0x1006);
  CHECK(opt(SOL_SOCKET, SO_SNDTIMEO) == 0x1005 && opt(SOL_SOCKET, SO_ACCEPTCONN) == 2 && opt(SOL_SOCKET, SO_PROTOCOL) == 0x1016 && opt(SOL_SOCKET, SO_PEERCRED) == -1);
  CHECK(opt(IPPROTO_TCP, TCP_NODELAY) == 1 && opt(IPPROTO_TCP, TCP_MAXSEG) == 2 && opt(IPPROTO_TCP, TCP_CORK) == 4 && opt(IPPROTO_TCP, TCP_KEEPIDLE) == 0x100);
  CHECK(opt(IPPROTO_TCP, TCP_KEEPINTVL) == 0x200 && opt(IPPROTO_TCP, TCP_KEEPCNT) == 0x400 && opt(IPPROTO_TCP, TCP_INFO) == -1);
  CHECK(opt(IPPROTO_IP, IP_TOS) == 3 && opt(IPPROTO_IP, IP_TTL) == 4 && opt(IPPROTO_IP, IP_HDRINCL) == 2 && opt(IPPROTO_IP, IP_MULTICAST_IF) == 9 && opt(IPPROTO_IP, IP_MULTICAST_TTL) == 10);
  CHECK(opt(IPPROTO_IP, IP_MULTICAST_LOOP) == 11 && opt(IPPROTO_IP, IP_ADD_MEMBERSHIP) == 12 && opt(IPPROTO_IP, IP_DROP_MEMBERSHIP) == 13 && opt(IPPROTO_IP, IP_MTU_DISCOVER) == -1);
  CHECK(opt(IPPROTO_IPV6, IPV6_V6ONLY) == 27 && opt(IPPROTO_IPV6, IPV6_UNICAST_HOPS) == 4 && opt(IPPROTO_IPV6, IPV6_MULTICAST_IF) == 9);
  CHECK(opt(IPPROTO_IPV6, IPV6_MULTICAST_HOPS) == 10 && opt(IPPROTO_IPV6, IPV6_MULTICAST_LOOP) == 11 && opt(77, 1) == -1);

  uint8_t c[ADDR_MAX];
  struct sockaddr_in in = {.sin_family = AF_INET, .sin_port = htons(443), .sin_addr.s_addr = 0x04030201}, back;
  uint32_t room = sizeof back;
  CHECK(address_to_console(&in, sizeof in, c) == 16 && !memcmp(c, "\20\2\1\273\1\2\3\4\0\0\0\0\0\0\0\0", 16));
  address_from_console(c, 16, &back, &room);
  CHECK(room == 16 && !memcmp(&in, &back, 16));
  uint8_t small[5] = {9, 9, 9, 9, 9};
  room = 4;
  address_from_console(c, 16, small, &room);
  CHECK(room == 16 && small[0] == AF_INET && small[1] == 0 && small[2] == 1 && small[4] == 9);
  struct sockaddr_in6 six = {.sin6_family = AF_INET6, .sin6_port = htons(80), .sin6_addr.s6_addr = {1, 2, 3}, .sin6_scope_id = 7}, six_back;
  room = sizeof six_back;
  CHECK(address_to_console(&six, sizeof six, c) == 28 && c[0] == 28 && c[1] == 28 && c[3] == 80 && c[8] == 1 && c[24] == 7);
  address_from_console(c, 28, &six_back, &room);
  CHECK(room == 28 && !memcmp(&six, &six_back, 28));
  struct sockaddr_un un = {.sun_family = AF_UNIX, .sun_path = "x"};
  CHECK(address_to_console(&un, 4, c) == 4 && c[0] == 4 && c[1] == 1 && c[2] == 'x' && !address_to_console(&un, sizeof un, c));
  un.sun_path[0] = 0;
  CHECK(!address_to_console(&un, 10, c) && !address_to_console(NULL, 16, c) && !address_to_console(&in, 1, c));
  in.sin_family = AF_NETLINK;
  CHECK(!address_to_console(&in, 16, c));

  CHECK(poll_to_console(POLLIN | POLLOUT) == 5 && poll_to_console(POLLWRNORM) == 4 && poll_to_console(POLLWRBAND) == 0x100 && poll_to_console(POLLRDHUP | POLLIN) == 1);
  CHECK(poll_from_console(5, POLLIN | POLLOUT) == (POLLIN | POLLOUT) && poll_from_console(4, POLLWRNORM) == POLLWRNORM && poll_from_console(0x100, POLLWRBAND) == POLLWRBAND);
  CHECK(poll_from_console(0x11, POLLIN) == (POLLIN | POLLHUP) && poll_from_console(0x11, POLLIN | POLLRDHUP) == (POLLIN | POLLHUP | POLLRDHUP) && poll_from_console(0x20, 0) == POLLNVAL);
  fd_set f;
  FD_ZERO(&f);
  FD_SET(5, &f); FD_SET(700, &f);
  CHECK(((struct linux_fd_set*)&f)->bits[0] == 1ull << 5 && ((struct linux_fd_set*)&f)->bits[10] == 1ull << 60);
  if (!bad) puts("ok   ps5 abi_net (layouts, numbers, addresses)");
  return bad;
}
