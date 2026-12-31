// SPDX-License-Identifier: GPL-3.0-or-later
/* egl_tls.c: values per thread, before and after a thread enters and leaves the program, destructors, ended threads. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include "core_internal.h"

_Thread_local struct guest_thread test_guest_thread;
_Noreturn void core_die(const char* f, ...) { puts(f); exit(1); }
int guest_thread_enter_slow(int s) { (void)s; abort(); }
int vars_fresh(int), vars_kept(int), *vars_seven(void);
int __cxa_thread_atexit_impl(void (*)(void*), void*, void*);

static int bad, order;
#define CHECK(x) do { if (!(x)) { __atomic_add_fetch(&bad, 1, __ATOMIC_RELAXED); printf("line %d: %s\n", __LINE__, #x); } } while (0)
static void enter(int on) { test_guest_thread.magic = on ? GUEST_MAGIC : 0; if (!on) test_guest_thread.tls_block = NULL; }
static void last(void* p) { CHECK(*vars_seven() == *(int*)p); order = order * 10 + 2; }
static void first(void* p) { CHECK(*vars_seven() == *(int*)p); order = order * 10 + 1; __cxa_thread_atexit_impl(last, p, NULL); }

static void* run(void* p) {
  int mark = 100 + (int)(intptr_t)p;
  static int ordered = 100;
  if (mark % 2) enter(1);            /* half of them start inside the program */
  CHECK(!vars_fresh(mark));
  enter(mark % 2 == 0);              /* across the border: the same variables */
  int* here = vars_seven();
  CHECK(!vars_kept(mark));
  enter(1);
  CHECK(!vars_kept(mark) && here == vars_seven());
  for (int i = 0; i < 1000; ++i) { *vars_seven() += 1; if (i % 100 == 0) sched_yield(); }
  CHECK(*vars_seven() == mark + 1000);
  *vars_seven() = mark;
  if (!p) { __cxa_thread_atexit_impl(last, &ordered, NULL); __cxa_thread_atexit_impl(first, &ordered, NULL); }
  if (mark % 3) enter(0);            /* some never leave: threads of the system */
  return NULL;
}

int main(void) {
  pthread_t t[16];
  for (int round = 0; round < 30; ++round) {
    order = 0;
    for (intptr_t i = 0; i < 16; ++i) pthread_create(&t[i], NULL, run, (void*)i);
    for (int i = 0; i < 16; ++i) pthread_join(t[i], NULL);
    CHECK(order == 122); /* the newest first, also one that is added by another */
  }
  printf("%s egl thread variables\n", bad ? "FAIL" : "ok  ");
  return bad != 0;
}
