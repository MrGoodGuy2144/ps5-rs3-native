// SPDX-License-Identifier: GPL-3.0-or-later
/* Thread stacks are used again, and a stack overflow still reaches the crash report's handler.
 * sources: -include tests/ps5/pc/fake_pc.h tests/ps5/pc/fake_pc.c src/ps5/threads_sync.c src/ps5/threads_time.c src/ps5/threads_thread.c src/ps5/threads_signal.c */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "threads.h"
int ps5_pthread_attr_init(struct linux_attr*);
int ps5_pthread_attr_setstacksize(struct linux_attr*, uint64_t);
int ps5_pthread_attr_setdetachstate(struct linux_attr*, int);
int ps5_pthread_create(struct thr**, const struct linux_attr*, void* (*)(void*), void*);
int ps5_pthread_join(struct thr*, void**);
int ps5_sigaltstack(const struct linux_stack*, struct linux_stack*);
static int bad, running;
static char *lowest = (char*)-1, *highest;
#define CHECK(c) do { if (!(c)) { printf("FAIL stacks line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)

static void* note(void* p) {
  char here;
  static uint32_t lock;
  low_lock(&lock);
  if (&here < lowest) lowest = &here;
  if (&here > highest) highest = &here;
  low_unlock(&lock);
  __atomic_fetch_sub(&running, 1, __ATOMIC_SEQ_CST);
  return p;
}
static void on_crash(int n) { (void)n; _exit(42); }
static __attribute__((noinline)) int deeper(volatile char* p) {
  volatile char b[2048];
  b[0] = p ? p[0] : 1;
  return b[0] ? deeper(b) + b[0] : 0;
}
static void* overflow(void* mode) {
  static char own[65536];
  struct linux_stack on = {own, 0, sizeof own}, off = {0, LINUX_SS_DISABLE, 0}, seen;
  if (ps5_sigaltstack(NULL, &seen) || seen.flags != LINUX_SS_DISABLE) _exit(1); /* ours stays hidden */
  if (mode) { ps5_sigaltstack(&on, NULL); ps5_sigaltstack(&off, NULL); }          /* and comes back */
  return (void*)(long)deeper(NULL);
}
static int overflow_ends_with(void* mode) {
  int status = 0;
  pid_t p = fork();
  if (!p) {
    struct sigaction a;
    struct thr* t;
    memset(&a, 0, sizeof a);
    a.sa_handler = on_crash;
    a.sa_flags = SA_ONSTACK;
    sigaction(SIGSEGV, &a, NULL);
    ps5_pthread_create(&t, NULL, overflow, mode);
    ps5_pthread_join(t, NULL);
    _exit(2);
  }
  waitpid(p, &status, 0);
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}
int main(void) {
  struct linux_attr a;
  struct thr* t;
  ps5_pthread_attr_init(&a);
  ps5_pthread_attr_setstacksize(&a, 1 << 20);
  for (int i = 0; i < 2000; ++i) { running = 1; CHECK(!ps5_pthread_create(&t, &a, note, NULL) && !ps5_pthread_join(t, NULL)); }
  CHECK(highest - lowest < 0x10000); /* always the same one */
  ps5_pthread_attr_setdetachstate(&a, 1);
  for (int i = 0; i < 2000; ++i) {
    __atomic_store_n(&running, 1, __ATOMIC_SEQ_CST);
    CHECK(!ps5_pthread_create(&t, &a, note, NULL));
    while (__atomic_load_n(&running, __ATOMIC_SEQ_CST)) host_yield();
  }
  CHECK(highest - lowest < 16 << 20);
  CHECK(overflow_ends_with(NULL) == 42);
  CHECK(overflow_ends_with(&a) == 42);
  if (!bad) puts("ok   ps5 stacks (4000 threads on a few stacks, overflow is reported)");
  return bad;
}
