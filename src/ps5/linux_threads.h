// SPDX-License-Identifier: GPL-3.0-or-later
/* Threads, time and signals as the Linux program sees them (x86-64, glibc).
 * Compared with the real headers by tests/ps5/abi_threads.c. */
#pragma once
#include "linux_abi.h"

/* ---- glibc's object sizes; the first bytes of a mutex are also set by static initialisers ---- */
struct linux_mutex {        /* pthread_mutex_t, 40 bytes; all zero = unlocked normal mutex */
  uint32_t lock;            /* 0 free, 1 held, 2 held and someone may sleep */
  uint32_t count;           /* depth of a recursive mutex */
  int32_t owner;            /* thread id, only kept for recursive and errorcheck mutexes */
  uint32_t users;
  int32_t kind;             /* offset 16: PTHREAD_*_MUTEX_INITIALIZER_NP put 1, 2 or 3 here */
  uint32_t rest[5];
};
struct linux_cond {         /* pthread_cond_t, 48 bytes */
  uint32_t lock;
  uint32_t clock;           /* LINUX_CLOCK_REALTIME (0) or _MONOTONIC (1) */
  void *head, *tail;        /* waiters, oldest first */
  uint32_t inside;          /* threads that still use this object */
  uint32_t rest[5];
};
struct linux_rwlock {       /* pthread_rwlock_t, 56 bytes */
  uint32_t state;
  int32_t writer;           /* thread id of the writer */
  uint32_t rest[12];
};
struct linux_sem { uint32_t value, waiters; uint32_t rest[6]; }; /* sem_t, 32 bytes */
struct linux_attr {         /* pthread_attr_t, 56 bytes */
  uint64_t stacksize, guardsize;
  int32_t detached, stack_set;
  uint32_t rest[8];
};
typedef int32_t linux_once_t, linux_mutexattr_t, linux_condattr_t;
typedef uint32_t linux_key_t;
_Static_assert(sizeof(struct linux_mutex) == 40 && offsetof(struct linux_mutex, kind) == 16, "mutex");
_Static_assert(sizeof(struct linux_cond) == 48, "cond");
_Static_assert(sizeof(struct linux_rwlock) == 56, "rwlock");
_Static_assert(sizeof(struct linux_sem) == 32, "sem");
_Static_assert(sizeof(struct linux_attr) == 56, "attr");

enum {
  LINUX_MUTEX_NORMAL = 0, LINUX_MUTEX_RECURSIVE = 1, LINUX_MUTEX_ERRORCHECK = 2, LINUX_MUTEX_ADAPTIVE = 3,
  LINUX_CLOCK_REALTIME = 0, LINUX_CLOCK_MONOTONIC = 1, LINUX_CLOCK_PROCESS_CPUTIME_ID = 2, LINUX_CLOCK_THREAD_CPUTIME_ID = 3,
  LINUX_CLOCK_MONOTONIC_RAW = 4, LINUX_CLOCK_REALTIME_COARSE = 5, LINUX_CLOCK_MONOTONIC_COARSE = 6, LINUX_CLOCK_BOOTTIME = 7,
  LINUX_KEYS_MAX = 1024, LINUX_SCHED_OTHER = 0, LINUX_SCHED_FIFO = 1, LINUX_SCHED_RR = 2,
  LINUX_FUTEX_WAIT = 0, LINUX_FUTEX_WAKE = 1, LINUX_FUTEX_WAIT_BITSET = 9, LINUX_FUTEX_WAKE_BITSET = 10,
  LINUX_FUTEX_PRIVATE_FLAG = 128, LINUX_FUTEX_CLOCK_REALTIME = 256,
  LINUX_SYS_sched_yield = 24, LINUX_SYS_getpid = 39, LINUX_SYS_gettid = 186, LINUX_SYS_futex = 202,
  LINUX_SYS_clock_gettime = 228, LINUX_SYS_tgkill = 234, LINUX_SYS_getrandom = 318,
};

struct linux_tm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; linux_long tm_gmtoff; const char* tm_zone; };
struct linux_sched_param { int sched_priority; };

/* ---- signals: X(name, Linux number, console number; 0 = the console has none) ---- */
#define LINUX_SIGNAL_LIST(X) \
  X(SIGHUP, 1, 1) X(SIGINT, 2, 2) X(SIGQUIT, 3, 3) X(SIGILL, 4, 4) X(SIGTRAP, 5, 5) X(SIGABRT, 6, 6) X(SIGBUS, 7, 10) \
  X(SIGFPE, 8, 8) X(SIGKILL, 9, 9) X(SIGUSR1, 10, 30) X(SIGSEGV, 11, 11) X(SIGUSR2, 12, 31) X(SIGPIPE, 13, 13) \
  X(SIGALRM, 14, 14) X(SIGTERM, 15, 15) X(SIGSTKFLT, 16, 0) X(SIGCHLD, 17, 20) X(SIGCONT, 18, 19) X(SIGSTOP, 19, 17) \
  X(SIGTSTP, 20, 18) X(SIGTTIN, 21, 21) X(SIGTTOU, 22, 22) X(SIGURG, 23, 16) X(SIGXCPU, 24, 24) X(SIGXFSZ, 25, 25) \
  X(SIGVTALRM, 26, 26) X(SIGPROF, 27, 27) X(SIGWINCH, 28, 28) X(SIGIO, 29, 23) X(SIGPWR, 30, 0) X(SIGSYS, 31, 12)
enum {
#define X(name, linux_nr, console) LINUX_##name = linux_nr,
  LINUX_SIGNAL_LIST(X)
#undef X
  LINUX_NSIG = 65
};
#define LINUX_SA_NOCLDSTOP 1u
#define LINUX_SA_NOCLDWAIT 2u
#define LINUX_SA_SIGINFO 4u
#define LINUX_SA_ONSTACK 0x08000000u
#define LINUX_SA_RESTART 0x10000000u
#define LINUX_SA_NODEFER 0x40000000u
#define LINUX_SA_RESETHAND 0x80000000u
enum { LINUX_SS_ONSTACK = 1, LINUX_SS_DISABLE = 2, LINUX_SIG_BLOCK = 0, LINUX_SIG_UNBLOCK = 1, LINUX_SIG_SETMASK = 2 };

typedef struct { uint64_t bits[16]; } linux_sigset_t; /* bit n-1 = signal n */
struct linux_sigaction { void* handler; linux_sigset_t mask; int32_t flags; void* restorer; };
struct linux_stack { void* sp; int32_t flags; uint64_t size; };
struct linux_siginfo { int32_t signo, err, code, pad; union { void* addr; struct { int32_t pid; uint32_t uid; } kill; uint64_t rest[14]; } u; };
enum { LINUX_REG_R8, LINUX_REG_R9, LINUX_REG_R10, LINUX_REG_R11, LINUX_REG_R12, LINUX_REG_R13, LINUX_REG_R14, LINUX_REG_R15,
       LINUX_REG_RDI, LINUX_REG_RSI, LINUX_REG_RBP, LINUX_REG_RBX, LINUX_REG_RDX, LINUX_REG_RAX, LINUX_REG_RCX, LINUX_REG_RSP,
       LINUX_REG_RIP, LINUX_REG_EFL, LINUX_REG_CSGSFS, LINUX_REG_ERR, LINUX_REG_TRAPNO, LINUX_REG_OLDMASK, LINUX_REG_CR2 };
struct linux_ucontext {     /* ucontext_t, 968 bytes */
  uint64_t flags; void* link; struct linux_stack stack;
  int64_t gregs[23]; void* fpregs; uint64_t reserved[8];
  linux_sigset_t sigmask;
  uint8_t fpmem[512]; uint64_t ssp[4];
};
_Static_assert(sizeof(struct linux_sigaction) == 152 && sizeof(struct linux_stack) == 24 && sizeof(struct linux_siginfo) == 128, "signals");
_Static_assert(offsetof(struct linux_ucontext, gregs) == 40 && sizeof(struct linux_ucontext) == 968, "ucontext");
