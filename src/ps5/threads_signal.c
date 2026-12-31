// SPDX-License-Identifier: GPL-3.0-or-later
/* Signals of the program. The crash signals stay with the core's crash report
 * (core_owns_signal); for them the program's handler is only remembered. */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include "core.h"
#include "threads.h"
#include "threads_signal_map.h"

static struct linux_sigaction g_actions[LINUX_NSIG];
static uint32_t g_lock;

int signal_number(int n) {
#ifdef __linux__ /* tests on the PC */
  return signal_to_console(n) < 0 ? -1 : n;
#else
  return signal_to_console(n);
#endif
}
static int number_back(int n) {
#ifdef __linux__
  return n;
#else
  return signal_from_console(n);
#endif
}
#define BIT(n) (1ull << ((n) - 1))
static void mask_to_console(const linux_sigset_t* in, sigset_t* out) {
  sigemptyset(out);
  for (int n = 1; n < 32; ++n) if ((in->bits[0] & BIT(n)) && signal_number(n) > 0) sigaddset(out, signal_number(n));
}
static void mask_from_console(const sigset_t* in, linux_sigset_t* out) {
  memset(out, 0, sizeof *out);
  for (int n = 1; n < 32; ++n) if (signal_number(n) > 0 && sigismember(in, signal_number(n)) == 1) out->bits[0] |= BIT(n);
}
static int fail(int e) { guest_set_errno(e); return -1; }

/* Linux always passes all three arguments, with or without SA_SIGINFO. */
static void call_handler(int n, struct linux_siginfo* info, struct linux_ucontext* u) {
  /* No lock here: the signal may arrive while this thread changes the table. */
  void* h = __atomic_load_n(&g_actions[n].handler, __ATOMIC_ACQUIRE);
  if ((uint32_t)g_actions[n].flags & LINUX_SA_RESETHAND) __atomic_store_n(&g_actions[n].handler, NULL, __ATOMIC_RELEASE);
  if ((uintptr_t)h > 1) ((void (*)(int, struct linux_siginfo*, void*))h)(n, info, u);
}
static void on_signal(int console, siginfo_t* si, void* context) {
  int host_error = errno;
  guest_thread_enter(); /* it may hit a thread of the system */
  int n = number_back(console), e = guest_self()->guest_errno;
  struct linux_siginfo info = {.signo = n};
  struct linux_ucontext u;
  if (si) {
    info.err = linux_errno(si->si_errno);
    info.code = signal_code_from_console(n, si->si_code);
    if (info.code <= 0) { info.u.kill.pid = si->si_pid; info.u.kill.uid = si->si_uid; }
    else info.u.addr = si->si_addr;
  }
#ifndef __linux__
  context_from_console(context, &u);
#else
  memset(&u, 0, sizeof u);
#endif
  call_handler(n, &info, &u);
#ifndef __linux__
  context_to_console(&u, context);
#else
  (void)context;
#endif
  guest_set_errno(e);
  errno = host_error;
}

int ps5_sigaction(int n, const struct linux_sigaction* new, struct linux_sigaction* old) {
  if (n < 1 || n >= LINUX_NSIG || (new && (n == LINUX_SIGKILL || n == LINUX_SIGSTOP))) return fail(LINUX_EINVAL);
  int console = signal_number(n), r = 0;
  if (new && console < 0) { CORE_LOG_ONCE("handler for real-time signal %d refused", n); return fail(LINUX_EINVAL); }
  low_lock(&g_lock);
  struct linux_sigaction before = g_actions[n];
  if (new) {
    g_actions[n] = *new;
    if (console > 0 && !core_owns_signal(console)) {
      struct sigaction a;
      memset(&a, 0, sizeof a);
      mask_to_console(&new->mask, &a.sa_mask);
      a.sa_flags = signal_flags_to_console((uint32_t)new->flags);
#ifdef __linux__
      a.sa_flags = new->flags;
#endif
      if ((uintptr_t)new->handler > 1) { a.sa_sigaction = on_signal; a.sa_flags |= SA_SIGINFO; }
      else a.sa_handler = new->handler ? SIG_IGN : SIG_DFL;
      if (sigaction(console, &a, NULL)) { r = linux_errno(errno); g_actions[n] = before; }
    }
  }
  low_unlock(&g_lock);
  if (r) return fail(r);
  if (old) *old = before;
  return 0;
}
void signals_reset(void) {
  struct linux_sigaction none;
  memset(&none, 0, sizeof none);
  for (int n = 1; n < 32; ++n) if (g_actions[n].handler) ps5_sigaction(n, &none, NULL);
}
void* ps5_signal(int n, void* handler) {
  struct linux_sigaction a = {.handler = handler, .flags = (int32_t)LINUX_SA_RESTART}, old;
  return ps5_sigaction(n, &a, &old) ? (void*)-1 : old.handler;
}

/* ---- signal stacks. While the program has none, a thread uses a small one of ours, so that
 * the crash report also works after a stack overflow. The program never sees it. ---- */
static int use_stack(void* sp, uint64_t size, stack_t* before) {
  stack_t a;
  memset(&a, 0, sizeof a);
  a.ss_sp = sp;
  a.ss_size = size;
  a.ss_flags = sp ? 0 : SS_DISABLE;
  return sigaltstack(&a, before) ? linux_errno(errno) : 0;
}
void signals_thread_starts(void* stack, uint64_t size) {
  struct thr* t = thr_self();
  int r = use_stack(stack, size, NULL);
  if (r) { CORE_LOG_ONCE("no signal stack for crash reports (error %d)", r); return; }
  t->crash_stack = stack;
  t->crash_stack_size = size;
}
int ps5_sigaltstack(const struct linux_stack* new, struct linux_stack* old) {
  struct thr* t = thr_self();
  struct linux_stack before = t->signal_stack;
  char here;
  if (before.sp) before.flags = &here >= (char*)before.sp && &here < (char*)before.sp + before.size ? LINUX_SS_ONSTACK : 0;
  else before.flags = LINUX_SS_DISABLE;
  if (new) {
    if (new->flags & ~(LINUX_SS_DISABLE | LINUX_SS_ONSTACK)) return fail(LINUX_EINVAL);
    if (before.flags == LINUX_SS_ONSTACK) return fail(LINUX_EPERM);
    int off = new->flags & LINUX_SS_DISABLE;
    if (!off && new->size < 2048) return fail(LINUX_ENOMEM);
    int r = off ? use_stack(t->crash_stack, t->crash_stack_size, NULL) : use_stack(new->sp, new->size, NULL);
    if (r) return fail(r);
    if (off) memset(&t->signal_stack, 0, sizeof t->signal_stack);
    else t->signal_stack = *new;
  }
  if (old) *old = before;
  return 0;
}

int ps5_pthread_sigmask(int how, const linux_sigset_t* new, linux_sigset_t* old) {
  sigset_t a, b;
  if (new && (how < 0 || how > 2)) return LINUX_EINVAL;
  if (new) mask_to_console(new, &a);
  int r = pthread_sigmask(how == LINUX_SIG_BLOCK ? SIG_BLOCK : how == LINUX_SIG_UNBLOCK ? SIG_UNBLOCK : SIG_SETMASK, new ? &a : NULL, &b);
  if (r) return linux_errno(r);
  if (old) mask_from_console(&b, old);
  return 0;
}
int ps5_sigprocmask(int how, const linux_sigset_t* new, linux_sigset_t* old) {
  int r = ps5_pthread_sigmask(how, new, old);
  return r ? fail(r) : 0;
}

/* ---- sending: only to ourselves ---- */
int signal_self(int n) {
  if (!n) return 0;
  int console = signal_number(n);
  if (n < 0 || console <= 0) return LINUX_EINVAL;
  if (core_owns_signal(console) && (uintptr_t)g_actions[n].handler > 0) { /* not installed with the system: call it here */
    struct linux_siginfo info = {.signo = n, .code = -6, .u.kill.pid = host_getpid()};
    struct linux_ucontext u;
    memset(&u, 0, sizeof u);
    call_handler(n, &info, &u);
    return 0;
  }
  return linux_errno(pthread_kill(pthread_self(), console));
}
int ps5_raise(int n) { int r = signal_self(n); return r ? fail(r) : 0; }
int ps5_pthread_kill(struct thr* t, int n) {
  while (!__atomic_load_n(&t->host, __ATOMIC_ACQUIRE)) host_yield(); /* not running yet */
  return thr_signal(t->tid, n); }
int ps5_kill(int pid, int n) {
  if (pid && pid != host_getpid()) { CORE_LOG_ONCE("kill of another process refused (signal %d)", n); return fail(LINUX_ESRCH); }
  return ps5_raise(n); /* any thread of the process may get it: take this one */
}

int ps5_sigemptyset(linux_sigset_t* s) { memset(s, 0, sizeof *s); return 0; }
int ps5_sigfillset(linux_sigset_t* s) { memset(s, 0xff, sizeof *s); return 0; }
static int set_bit(linux_sigset_t* s, int n, int on) {
  if (n < 1 || n >= LINUX_NSIG) return fail(LINUX_EINVAL);
  if (on < 0) return (s->bits[0] & BIT(n)) != 0;
  if (on) s->bits[0] |= BIT(n); else s->bits[0] &= ~BIT(n);
  return 0;
}
int ps5_sigaddset(linux_sigset_t* s, int n) { return set_bit(s, n, 1); }
int ps5_sigdelset(linux_sigset_t* s, int n) { return set_bit(s, n, 0); }
int ps5_sigismember(const linux_sigset_t* s, int n) { return set_bit((linux_sigset_t*)s, n, -1); }
