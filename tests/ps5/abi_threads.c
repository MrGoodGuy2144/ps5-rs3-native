// SPDX-License-Identifier: GPL-3.0-or-later
/* linux_threads.h against the real headers, and the signal conversions.
 * sources: src/ps5/linux_errno.c */
#define _GNU_SOURCE
#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <stdio.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include "threads_signal_map.h"
#define SAME(a, b) _Static_assert((long)(a) == (long)(b), #a " / " #b)
SAME(sizeof(struct linux_mutex), sizeof(pthread_mutex_t)); SAME(sizeof(struct linux_cond), sizeof(pthread_cond_t));
SAME(sizeof(struct linux_rwlock), sizeof(pthread_rwlock_t)); SAME(sizeof(struct linux_sem), sizeof(sem_t));
SAME(sizeof(struct linux_attr), sizeof(pthread_attr_t)); SAME(sizeof(linux_once_t), sizeof(pthread_once_t));
SAME(sizeof(linux_mutexattr_t), sizeof(pthread_mutexattr_t)); SAME(sizeof(linux_condattr_t), sizeof(pthread_condattr_t));
SAME(sizeof(linux_key_t), sizeof(pthread_key_t)); SAME(sizeof(linux_pthread_t), sizeof(pthread_t));
SAME(LINUX_MUTEX_NORMAL, PTHREAD_MUTEX_NORMAL); SAME(LINUX_MUTEX_RECURSIVE, PTHREAD_MUTEX_RECURSIVE);
SAME(LINUX_MUTEX_ERRORCHECK, PTHREAD_MUTEX_ERRORCHECK); SAME(LINUX_MUTEX_ADAPTIVE, PTHREAD_MUTEX_ADAPTIVE_NP);
SAME(LINUX_KEYS_MAX, PTHREAD_KEYS_MAX); SAME(LINUX_SCHED_FIFO, SCHED_FIFO); SAME(LINUX_SCHED_RR, SCHED_RR);
SAME(LINUX_CLOCK_REALTIME, CLOCK_REALTIME); SAME(LINUX_CLOCK_MONOTONIC, CLOCK_MONOTONIC); SAME(LINUX_CLOCK_PROCESS_CPUTIME_ID, CLOCK_PROCESS_CPUTIME_ID);
SAME(LINUX_CLOCK_THREAD_CPUTIME_ID, CLOCK_THREAD_CPUTIME_ID); SAME(LINUX_CLOCK_MONOTONIC_RAW, CLOCK_MONOTONIC_RAW);
SAME(LINUX_CLOCK_REALTIME_COARSE, CLOCK_REALTIME_COARSE); SAME(LINUX_CLOCK_MONOTONIC_COARSE, CLOCK_MONOTONIC_COARSE); SAME(LINUX_CLOCK_BOOTTIME, CLOCK_BOOTTIME);
SAME(LINUX_FUTEX_WAIT, FUTEX_WAIT); SAME(LINUX_FUTEX_WAKE, FUTEX_WAKE); SAME(LINUX_FUTEX_WAIT_BITSET, FUTEX_WAIT_BITSET); SAME(LINUX_FUTEX_WAKE_BITSET, FUTEX_WAKE_BITSET);
SAME(LINUX_FUTEX_PRIVATE_FLAG, FUTEX_PRIVATE_FLAG); SAME(LINUX_FUTEX_CLOCK_REALTIME, FUTEX_CLOCK_REALTIME);
SAME(LINUX_SYS_sched_yield, SYS_sched_yield); SAME(LINUX_SYS_getpid, SYS_getpid); SAME(LINUX_SYS_gettid, SYS_gettid); SAME(LINUX_SYS_futex, SYS_futex);
SAME(LINUX_SYS_clock_gettime, SYS_clock_gettime); SAME(LINUX_SYS_tgkill, SYS_tgkill); SAME(LINUX_SYS_getrandom, SYS_getrandom);
SAME(sizeof(struct linux_tm), sizeof(struct tm)); SAME(offsetof(struct linux_tm, tm_gmtoff), offsetof(struct tm, tm_gmtoff)); SAME(offsetof(struct linux_tm, tm_zone), offsetof(struct tm, tm_zone));
#define X(name, linux_nr, console) SAME(name, linux_nr);
LINUX_SIGNAL_LIST(X)
#undef X
SAME((unsigned)LINUX_SA_SIGINFO, SA_SIGINFO); SAME((int)LINUX_SA_ONSTACK, (int)SA_ONSTACK); SAME((int)LINUX_SA_RESTART, (int)SA_RESTART); SAME((int)LINUX_SA_NODEFER, (int)SA_NODEFER);
SAME((int)LINUX_SA_RESETHAND, (int)SA_RESETHAND); SAME(LINUX_SA_NOCLDSTOP, SA_NOCLDSTOP); SAME(LINUX_SA_NOCLDWAIT, SA_NOCLDWAIT);
SAME(LINUX_SS_DISABLE, SS_DISABLE); SAME(LINUX_SS_ONSTACK, SS_ONSTACK); SAME(LINUX_SIG_BLOCK, SIG_BLOCK); SAME(LINUX_SIG_UNBLOCK, SIG_UNBLOCK); SAME(LINUX_SIG_SETMASK, SIG_SETMASK);
SAME(sizeof(linux_sigset_t), sizeof(sigset_t)); SAME(sizeof(struct linux_sigaction), sizeof(struct sigaction));
SAME(offsetof(struct linux_sigaction, mask), offsetof(struct sigaction, sa_mask)); SAME(offsetof(struct linux_sigaction, flags), offsetof(struct sigaction, sa_flags));
SAME(offsetof(struct linux_stack, flags), offsetof(stack_t, ss_flags)); SAME(offsetof(struct linux_stack, size), offsetof(stack_t, ss_size)); SAME(sizeof(struct linux_stack), sizeof(stack_t));
SAME(sizeof(struct linux_siginfo), sizeof(siginfo_t)); SAME(offsetof(struct linux_siginfo, u), offsetof(siginfo_t, si_addr)); SAME(offsetof(struct linux_siginfo, u.kill.uid), offsetof(siginfo_t, si_uid));
SAME(offsetof(struct linux_siginfo, code), offsetof(siginfo_t, si_code));
SAME(sizeof(struct linux_ucontext), sizeof(ucontext_t)); SAME(offsetof(struct linux_ucontext, gregs), offsetof(ucontext_t, uc_mcontext.gregs));
SAME(offsetof(struct linux_ucontext, sigmask), offsetof(ucontext_t, uc_sigmask)); SAME(offsetof(struct linux_ucontext, fpregs), offsetof(ucontext_t, uc_mcontext.fpregs));
SAME(offsetof(struct linux_ucontext, stack), offsetof(ucontext_t, uc_stack));
SAME(LINUX_REG_R8, 0); SAME(LINUX_REG_RDI, 8); SAME(LINUX_REG_RSP, 15); SAME(LINUX_REG_RIP, 16); SAME(LINUX_REG_EFL, 17); SAME(LINUX_REG_ERR, 19); SAME(LINUX_REG_TRAPNO, 20); SAME(LINUX_REG_CR2, 22);

static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL abi_threads line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
int main(void) {
  /* what the static initialisers put into a mutex */
  pthread_mutex_t r = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP, e = PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP, a = PTHREAD_ADAPTIVE_MUTEX_INITIALIZER_NP;
  CHECK(((struct linux_mutex*)&r)->kind == 1 && ((struct linux_mutex*)&e)->kind == 2 && ((struct linux_mutex*)&a)->kind == 3);
  for (int n = 1; n < 32; ++n) {
    int c = signal_to_console(n);
    CHECK(c >= 0 && c < 32);
    if (c) CHECK(signal_from_console(c) == n);
    for (int m = 1; c && m < n; ++m) CHECK(signal_to_console(m) != c);
  }
  CHECK(signal_to_console(SIGBUS) == 10 && signal_to_console(SIGUSR1) == 30 && signal_to_console(SIGSYS) == 12 && signal_to_console(SIGCHLD) == 20);
  CHECK(signal_to_console(40) == -1 && signal_to_console(0) == -1 && signal_from_console(29) == 0 && signal_from_console(7) == 0);
  CHECK(signal_flags_to_console(0x48000000u) == 0x11); /* what the client asks for */
  CHECK(signal_flags_to_console(LINUX_SA_RESTART | LINUX_SA_RESETHAND | LINUX_SA_NOCLDSTOP | LINUX_SA_NOCLDWAIT | LINUX_SA_SIGINFO) == 0x2e);
  CHECK(signal_code_from_console(SIGSEGV, 1) == SEGV_MAPERR && signal_code_from_console(SIGSEGV, 2) == SEGV_ACCERR);
  CHECK(signal_code_from_console(SIGFPE, 2) == FPE_INTDIV && signal_code_from_console(SIGFPE, 1) == FPE_INTOVF && signal_code_from_console(SIGFPE, 3) == FPE_FLTDIV);
  CHECK(signal_code_from_console(SIGUSR1, 0x10001) == SI_USER && signal_code_from_console(SIGUSR1, 0x10007) == SI_TKILL);
  uint64_t console[64], before[64];
  for (int i = 0; i < 64; ++i) before[i] = console[i] = 0x1000ull + (uint64_t)i;
  struct linux_ucontext u;
  context_from_console(console, &u);
  CHECK(u.gregs[REG_RIP] == 0x1000 + 28 && u.gregs[REG_RSP] == 0x1000 + 31 && u.gregs[REG_RDI] == 0x1000 + 9 && u.gregs[REG_R15] == 0x1000 + 23);
  CHECK(u.gregs[REG_CR2] == 0x1000 + 25 && u.gregs[REG_ERR] == 0x1000 + 27 && u.gregs[REG_EFL] == 0x1000 + 30);
  context_to_console(&u, console);
  CHECK(!memcmp(console, before, sizeof before));
  u.gregs[REG_RIP] = 5;
  context_to_console(&u, console);
  CHECK(console[28] == 5);
  if (!bad) puts("ok   ps5 abi_threads (sizes, numbers, signal conversions)");
  return bad;
}
