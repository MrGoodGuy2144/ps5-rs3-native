// SPDX-License-Identifier: GPL-3.0-or-later
/* Sockets and name lookup as the Linux program sees them. Compared with the real headers by tests/ps5/abi_net.c. */
#pragma once
#include "linux_abi.h"
enum {
  LINUX_AF_UNSPEC = 0, LINUX_AF_UNIX = 1, LINUX_AF_INET = 2, LINUX_AF_INET6 = 10,
  LINUX_SOCK_STREAM = 1, LINUX_SOCK_DGRAM = 2, LINUX_SOCK_RAW = 3, LINUX_SOCK_NONBLOCK = 0x800, LINUX_SOCK_CLOEXEC = 0x80000,
  LINUX_IPPROTO_TCP = 6, LINUX_IPPROTO_UDP = 17,
  LINUX_SOL_SOCKET = 1, LINUX_SO_ERROR = 4, LINUX_SO_DOMAIN = 39,
  LINUX_MSG_NOSIGNAL = 0x4000,
  LINUX_POLLRDHUP = 0x2000,
  LINUX_FIONREAD = 0x541b, LINUX_FIONBIO = 0x5421, LINUX_FIOCLEX = 0x5451, LINUX_FIONCLEX = 0x5450,
  LINUX_FD_SETSIZE = 1024,
  LINUX_AI_PASSIVE = 1, LINUX_AI_CANONNAME = 2, LINUX_AI_NUMERICHOST = 4, LINUX_AI_V4MAPPED = 8, LINUX_AI_ALL = 0x10,
  LINUX_AI_ADDRCONFIG = 0x20, LINUX_AI_NUMERICSERV = 0x400,
  LINUX_EAI_BADFLAGS = -1, LINUX_EAI_NONAME = -2, LINUX_EAI_AGAIN = -3, LINUX_EAI_FAIL = -4, LINUX_EAI_NODATA = -5, LINUX_EAI_FAMILY = -6,
  LINUX_EAI_SOCKTYPE = -7, LINUX_EAI_SERVICE = -8, LINUX_EAI_ADDRFAMILY = -9, LINUX_EAI_MEMORY = -10, LINUX_EAI_SYSTEM = -11, LINUX_EAI_OVERFLOW = -12,
  LINUX_NI_NUMERICHOST = 1, LINUX_NI_NUMERICSERV = 2, LINUX_NI_NAMEREQD = 8, LINUX_NI_DGRAM = 16,
  LINUX_IFF_UP = 1, LINUX_IFF_BROADCAST = 2, LINUX_IFF_LOOPBACK = 8, LINUX_IFF_RUNNING = 0x40, LINUX_IFF_MULTICAST = 0x1000,
};
struct linux_sockaddr_in { uint16_t family, port; uint32_t addr; uint8_t zero[8]; };
struct linux_sockaddr_in6 { uint16_t family, port; uint32_t flow; uint8_t addr[16]; uint32_t scope; };
struct linux_addrinfo { int32_t flags, family, socktype, protocol; uint32_t addrlen; void* addr; char* canonname; struct linux_addrinfo* next; };
struct linux_hostent { char* name; char** aliases; int32_t addrtype, length; char** addr_list; };
struct linux_ifaddrs { struct linux_ifaddrs* next; char* name; uint32_t flags; void *addr, *netmask, *broadcast, *data; };
struct linux_pollfd { int32_t fd; int16_t events, revents; };
struct linux_fd_set { uint64_t bits[16]; };
