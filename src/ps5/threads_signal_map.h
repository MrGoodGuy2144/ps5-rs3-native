// SPDX-License-Identifier: GPL-3.0-or-later
/* Signal numbers, flags, siginfo and registers, console <-> Linux. Plain
 * numbers and bytes only: tested on the PC by tests/ps5/abi_threads.c. */
#pragma once
#include <string.h>
#include "linux_threads.h"

static inline int signal_to_console(int n) { /* 0: the console has no such signal, -1: not a Linux signal we know */
  switch (n) {
#define X(name, linux_nr, console) case linux_nr: return console;
    LINUX_SIGNAL_LIST(X)
#undef X
  }
  return -1;
}
static inline int signal_from_console(int n) {
  switch (n) {
#define X(name, linux_nr, console) case (console) ? (console) : -(linux_nr): return linux_nr;
    LINUX_SIGNAL_LIST(X)
#undef X
  }
  return 0;
}
/* sa_flags. The console's: ONSTACK 1, RESTART 2, RESETHAND 4, NOCLDSTOP 8, NODEFER 0x10, NOCLDWAIT 0x20. */
static inline int signal_flags_to_console(uint32_t f) {
  return (f & LINUX_SA_ONSTACK ? 1 : 0) | (f & LINUX_SA_RESTART ? 2 : 0) | (f & LINUX_SA_RESETHAND ? 4 : 0) |
         (f & LINUX_SA_NOCLDSTOP ? 8 : 0) | (f & LINUX_SA_NODEFER ? 0x10 : 0) | (f & LINUX_SA_NOCLDWAIT ? 0x20 : 0);
}
static inline int signal_code_from_console(int linux_signal, int code) {
  switch (code) {
    case 0x10001: return 0;     /* SI_USER: kill */
    case 0x10002: return -1;    /* SI_QUEUE */
    case 0x10006: return 0x80;  /* SI_KERNEL */
    case 0x10007: return -6;    /* a thread: SI_TKILL */
  }
  if (linux_signal == LINUX_SIGFPE && (code == 1 || code == 2)) return 3 - code; /* FPE_INTOVF and FPE_INTDIV are swapped */
  return code;
}

/* Registers in the console's ucontext, bytes from its start (measured; the SDK's header is 48 bytes off). */
#define CONSOLE_REGS(X) \
  X(RDI, 72) X(RSI, 80) X(RDX, 88) X(RCX, 96) X(R8, 104) X(R9, 112) X(RAX, 120) X(RBX, 128) X(RBP, 136) X(R10, 144) \
  X(R11, 152) X(R12, 160) X(R13, 168) X(R14, 176) X(R15, 184) X(RIP, 224) X(EFL, 240) X(RSP, 248)
static inline void context_from_console(const void* console, struct linux_ucontext* u) {
  const char* c = console;
  uint32_t trap;
  memset(u, 0, sizeof *u);
#define X(reg, at) memcpy(&u->gregs[LINUX_REG_##reg], c + at, 8);
  CONSOLE_REGS(X)
#undef X
  memcpy(&trap, c + 192, 4);
  /* The console numbers traps its own way: 12 = page fault, 9 = protection, 18 = division, 1 = invalid code. */
  u->gregs[LINUX_REG_TRAPNO] = trap == 12 ? 14 : trap == 9 ? 13 : trap == 18 ? 0 : trap == 1 ? 6 : (int64_t)trap;
  memcpy(&u->gregs[LINUX_REG_CR2], c + 200, 8);
  memcpy(&u->gregs[LINUX_REG_ERR], c + 216, 8);
}
/* A handler may change the registers, for example to go on somewhere else. */
static inline void context_to_console(const struct linux_ucontext* u, void* console) {
  char* c = console;
#define X(reg, at) memcpy(c + at, &u->gregs[LINUX_REG_##reg], 8);
  CONSOLE_REGS(X)
#undef X
}
