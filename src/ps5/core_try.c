// SPDX-License-Identifier: GPL-3.0-or-later
/* Runs a function that reads memory which may not be readable: if it crashes, only the function ends. */
#include <pthread.h>
#include <stdint.h>
#include "core_try.h"

int ps5__setjmp(uint64_t* at) __attribute__((returns_twice)); /* core_setjmp.S */
_Noreturn void ps5__longjmp(uint64_t* at, int value);

static pthread_mutex_t g_one = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_back[25];
static pthread_t g_thread;
static int g_on;

int core_try(void (*fn)(void*), void* arg) {
  volatile int done = 0;
  pthread_mutex_lock(&g_one);
  g_thread = pthread_self();
  if (!ps5__setjmp(g_back)) {
    __atomic_store_n(&g_on, 1, __ATOMIC_SEQ_CST);
    fn(arg);
    done = 1;
  }
  __atomic_store_n(&g_on, 0, __ATOMIC_SEQ_CST);
  pthread_mutex_unlock(&g_one);
  return done;
}
void core_try_catch(void) {
  if (__atomic_load_n(&g_on, __ATOMIC_SEQ_CST) && pthread_equal(g_thread, pthread_self())) ps5__longjmp(g_back, 1);
}
