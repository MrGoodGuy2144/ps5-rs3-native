// SPDX-License-Identifier: GPL-3.0-or-later
/* Families, options, flags and addresses, Linux <-> console, without any system
 * call. tests/ps5/abi_net.c checks the console's numbers on the PC; when the
 * socket code itself runs on the PC (run_net.c) both sides are Linux. */
#pragma once
#include <string.h>
#include "linux_net.h"
#if defined(__linux__) && !defined(CONSOLE_NUMBERS)
#define SAME_SYSTEM 1
#else
#define SAME_SYSTEM 0
#endif
#define PICK(linux_nr, console) (SAME_SYSTEM ? (linux_nr) : (console))

static inline int family_to_console(int f) { /* -1 = the console has none */
  switch (f) {
    case LINUX_AF_UNSPEC: case LINUX_AF_UNIX: case LINUX_AF_INET: return f;
    case LINUX_AF_INET6: return PICK(10, 28);
  }
  return -1;
}
static inline int family_from_console(int f) { return f == PICK(10, 28) ? LINUX_AF_INET6 : f; }

/* Flags of send and recv: OOB PEEK DONTROUTE CTRUNC TRUNC DONTWAIT EOR WAITALL NOSIGNAL */
#define NET_FLAGS(X) X(1, 1) X(2, 2) X(4, 4) X(8, 0x20) X(0x20, 0x10) X(0x40, 0x80) X(0x80, 8) X(0x100, 0x40) X(0x4000, 0x20000)
/* -1 = a flag the console does not know. MSG_MORE (0x8000) and MSG_CONFIRM (0x800) are only hints. */
static inline int msg_flags_to_console(int f) {
  int r = 0, known = 0x8800;
#define X(l, c) known |= l; if (f & l) r |= PICK(l, c);
  NET_FLAGS(X)
#undef X
  return f & ~known ? -1 : r;
}

/* ---- socket options ---- */
struct option { int level, name; }; /* name -1 = refused */
static inline struct option option_to_console(int level, int name) {
  struct option o = {level, -1};
  if (SAME_SYSTEM) { o.name = name; return o; }
#define O(l, c) case l: o.name = c; break;
  if (level == LINUX_SOL_SOCKET) {
    o.level = 0xffff;
    switch (name) {
      O(2, 4) O(3, 0x1008) O(4, 0x1007) O(5, 0x10) O(6, 0x20)            /* REUSEADDR TYPE ERROR DONTROUTE BROADCAST */
      O(7, 0x1001) O(8, 0x1002) O(9, 8) O(10, 0x100) O(13, 0x80)         /* SNDBUF RCVBUF KEEPALIVE OOBINLINE LINGER */
      O(15, 0x200) O(18, 0x1004) O(19, 0x1003) O(20, 0x1006) O(21, 0x1005) /* REUSEPORT RCVLOWAT SNDLOWAT RCVTIMEO SNDTIMEO */
      O(30, 2) O(38, 0x1016)                                             /* ACCEPTCONN PROTOCOL */
    }
  } else if (level == LINUX_IPPROTO_TCP) {
    switch (name) { O(1, 1) O(2, 2) O(3, 4) O(4, 0x100) O(5, 0x200) O(6, 0x400) } /* NODELAY MAXSEG CORK KEEPIDLE KEEPINTVL KEEPCNT */
  } else if (level == 0) { /* IP: TOS TTL HDRINCL MULTICAST_IF _TTL _LOOP, join, leave */
    switch (name) { O(1, 3) O(2, 4) O(3, 2) O(32, 9) O(33, 10) O(34, 11) O(35, 12) O(36, 13) }
  } else if (level == 41) { /* IPv6: UNICAST_HOPS MULTICAST_IF _HOPS _LOOP V6ONLY */
    switch (name) { O(16, 4) O(17, 9) O(18, 10) O(19, 11) O(26, 27) }
  }
#undef O
  return o;
}

/* ---- addresses. The console's first two bytes are length and family, Linux's a 16-bit family. ---- */
#define ADDR_MAX 128
/* Returns the length for the console, or 0 if it cannot be translated. */
static inline uint32_t address_to_console(const void* in, uint32_t n, uint8_t* out) {
  uint16_t family;
  if (!in || n < 2 || n > 110) return 0;
  memset(out, 0, ADDR_MAX);
  memcpy(out, in, n);
  if (SAME_SYSTEM) return n;
  memcpy(&family, in, 2);
  int f = family_to_console(family);
  if (f < 0) return 0;
  if (family == LINUX_AF_INET && n > 16) n = 16;
  if (family == LINUX_AF_INET6 && n > 28) n = 28;
  if (family == LINUX_AF_UNIX && (n > 106 || (n > 2 && !out[2]))) return 0; /* long paths, abstract names */
  out[0] = (uint8_t)n;
  out[1] = (uint8_t)f;
  return n;
}
/* Copies at most *room bytes and sets *room to the whole length, as Linux does. */
static inline void address_from_console(const uint8_t* in, uint32_t n, void* out, uint32_t* room) {
  uint8_t b[ADDR_MAX];
  if (n > ADDR_MAX) n = ADDR_MAX;
  memcpy(b, in, n);
  if (!SAME_SYSTEM && n >= 2) {
    uint16_t family = (uint16_t)family_from_console(in[1]);
    memcpy(b, &family, 2);
  }
  memcpy(out, b, n < *room ? n : *room);
  *room = n;
}

/* ---- poll. The same on both: IN 1, PRI 2, OUT 4, ERR 8, HUP 0x10, NVAL 0x20, RDNORM 0x40, RDBAND 0x80 ---- */
static inline int poll_to_console(int e) {
  if (SAME_SYSTEM) return e;
  return (e & 0xff) | (e & 0x100 ? 4 : 0) | (e & 0x200 ? 0x100 : 0); /* WRNORM is OUT there; RDHUP does not exist */
}
static inline int poll_from_console(int r, int asked) {
  if (SAME_SYSTEM) return r;
  int e = (r & 0xff) | (r & 0x100 ? 0x200 : 0);
  if ((r & 4) && (asked & 0x100)) e |= 0x100;
  if (!(asked & 4)) e &= ~4;
  if ((r & 0x10) && (asked & LINUX_POLLRDHUP)) e |= LINUX_POLLRDHUP; /* both directions closed includes theirs */
  return e;
}
