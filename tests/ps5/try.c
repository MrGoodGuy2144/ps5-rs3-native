// SPDX-License-Identifier: GPL-3.0-or-later
/* Reading memory that is not readable, with the handler set up as in core_crash.c.
 * sources: src/ps5/core_try.c src/ps5/core_setjmp.S */
#define _GNU_SOURCE
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "core_try.h"

static int caught;
static char stack[65536];
static void on_crash(int sig, siginfo_t* si, void* c) { (void)si; (void)c; ++caught; core_try_catch(); printf("FAIL try (signal %d)\n", sig); _Exit(1); }
static void reads(void* p) { volatile unsigned char sum = 0; for (int i = 0; i < 65536; ++i) sum += ((volatile unsigned char*)p)[i]; (void)sum; }
static void* work(void* m) {
  stack_t s = {.ss_sp = stack, .ss_size = sizeof stack};
  sigaltstack(&s, NULL);
  long ok = 0;
  for (int i = 0; i < 1000; ++i) ok += core_try(reads, m) + 2 * !core_try(reads, (char*)m + 32768);
  return (void*)ok;
}
int main(void) {
  struct sigaction a;
  memset(&a, 0, sizeof a);
  a.sa_sigaction = on_crash;
  a.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
  sigaction(SIGSEGV, &a, NULL);
  char* m = mmap(NULL, 131072, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  mprotect(m + 65536, 65536, PROT_NONE);
  pthread_t t;
  void* r;
  pthread_create(&t, NULL, work, m);
  pthread_join(t, &r);
  if ((long)r != 3000 || caught != 1000) { printf("FAIL try (%ld, %d caught)\n", (long)r, caught); return 1; }
  puts("ok   try (1000 reads of unreadable memory survived)");
  return 0;
}
