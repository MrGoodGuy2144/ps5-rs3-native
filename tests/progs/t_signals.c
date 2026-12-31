/* Handlers, masks, signal stacks, sending signals to oneself. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>
#include "../check.h"
static volatile int count, last, on_stack, code, sender, has_context, nested;
static char stack[65536];
static void plain(int n) { char c; ++count; last = n; on_stack = &c >= stack && &c < stack + sizeof stack; errno = 77; }
static void info(int n, siginfo_t* si, void* u) { ++count; last = si->si_signo == n ? n : -1; code = si->si_code; sender = si->si_pid; has_context = u != NULL; }
static void twice(int n) { if (++nested == 1) raise(n); }
static void set(int n, void* h, int flags) {
  struct sigaction a;
  memset(&a, 0, sizeof a);
  a.sa_handler = h;
  a.sa_flags = flags;
  if (sigaction(n, &a, NULL)) puts("FAIL sigaction");
}
static void* sleeper(void* p) { struct timespec t = {5, 0}, left = {0, 0}; int r = nanosleep(&t, &left); return (void*)(long)(r == -1 && errno == EINTR && left.tv_sec >= 1); }
int main(void) {
  struct sigaction a, old;
  static const int numbers[] = {SIGHUP, SIGUSR1, SIGUSR2, SIGCHLD, SIGCONT, SIGURG, SIGIO, SIGPIPE, SIGALRM, SIGTERM, SIGWINCH, SIGVTALRM};
  int good = 1;
  for (unsigned i = 0; i < sizeof numbers / sizeof *numbers; ++i) { set(numbers[i], plain, 0); last = 0; errno = 5; if (raise(numbers[i]) || last != numbers[i]) good = 0; }
  CHECK("each number arrives as itself", good && count == sizeof numbers / sizeof *numbers);
  good = 1;
  static const int crash[] = {SIGILL, SIGABRT, SIGBUS, SIGFPE, SIGSEGV, SIGSYS}; /* the client's list */
  for (int i = 0; i < 6; ++i) { set(crash[i], plain, SA_ONSTACK | SA_NODEFER); last = 0; if (raise(crash[i]) || last != crash[i]) good = 0; }
  CHECK("the client's crash handlers can be set and called", good);
  CHECK("sigaction tells the old handler", !sigaction(SIGSEGV, NULL, &old) && old.sa_handler == plain && (old.sa_flags & ~0x4000000) == (SA_ONSTACK | SA_NODEFER));
  for (int i = 0; i < 6; ++i) signal(crash[i], SIG_DFL);
  CHECK("bad numbers", sigaction(0, NULL, &old) == -1 && errno == EINVAL && sigaction(SIGKILL, &old, NULL) == -1 && errno == EINVAL && raise(99) == -1 && errno == EINVAL);

  stack_t ss = {.ss_sp = stack, .ss_size = sizeof stack}, was;
  CHECK("signal stack", !sigaltstack(&ss, NULL) && !sigaltstack(NULL, &was) && was.ss_sp == stack && was.ss_size == sizeof stack && was.ss_flags == 0);
  set(SIGUSR1, plain, SA_ONSTACK | SA_NODEFER);
  raise(SIGUSR1);
  CHECK("the handler runs on it", on_stack);
  ss.ss_flags = SS_DISABLE; ss.ss_sp = NULL; ss.ss_size = 0;
  CHECK("signal stack off", !sigaltstack(&ss, NULL) && !sigaltstack(NULL, &was) && was.ss_flags == SS_DISABLE);
  raise(SIGUSR1);
  CHECK("back on the normal stack", !on_stack);

  set(SIGUSR2, info, SA_SIGINFO);
  CHECK("siginfo from kill", !kill(getpid(), SIGUSR2) && last == SIGUSR2 && has_context);
  code = 1; sender = 0;
  CHECK("siginfo from tgkill", !syscall(SYS_tgkill, getpid(), syscall(SYS_gettid), SIGUSR2) && code <= 0 && sender == getpid());
  CHECK("kill with signal 0", !kill(getpid(), 0));
  set(SIGUSR2, twice, SA_NODEFER);
  raise(SIGUSR2);
  CHECK("SA_NODEFER: a handler inside itself", nested == 2);
  set(SIGUSR2, plain, SA_RESETHAND);
  raise(SIGUSR2);
  CHECK("SA_RESETHAND", !sigaction(SIGUSR2, NULL, &old) && old.sa_handler == SIG_DFL);

  sigset_t s, o;
  sigemptyset(&s); sigaddset(&s, SIGUSR1); sigaddset(&s, SIGURG);
  count = 0;
  CHECK("mask", !sigprocmask(SIG_BLOCK, &s, NULL) && !raise(SIGUSR1) && count == 0);
  CHECK("mask reads back", !pthread_sigmask(SIG_SETMASK, NULL, &o) && sigismember(&o, SIGUSR1) == 1 && sigismember(&o, SIGURG) == 1 && !sigismember(&o, SIGTERM));
  CHECK("the blocked signal comes later", !sigprocmask(SIG_UNBLOCK, &s, NULL) && count == 1 && last == SIGUSR1);
  signal(SIGUSR1, SIG_IGN);
  CHECK("ignored", !raise(SIGUSR1) && count == 1 && signal(SIGUSR1, plain) == SIG_IGN);

  pthread_t t;
  void* r;
  pthread_create(&t, NULL, sleeper, NULL);
  usleep(100000);
  CHECK("pthread_kill wakes a sleeping thread", !pthread_kill(t, SIGUSR1) && !pthread_join(t, &r) && r);
  return CHECK_END();
}
