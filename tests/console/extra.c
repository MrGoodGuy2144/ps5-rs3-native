// SPDX-License-Identifier: GPL-3.0-or-later
/* C library functions that only the test programs use, not the client: linked into the
 * tests for the console, so that the app needs no versions of them. */
#include <pthread.h>
#include <sched.h>
int abs(int x) { return x < 0 ? -x : x; }
int rand_r(unsigned* s) { *s = *s * 1103515245u + 12345u; return (int)(*s >> 16 & 0x7fff); }
struct barrier { unsigned want, here, round; };
_Static_assert(sizeof(struct barrier) <= sizeof(pthread_barrier_t), "barrier");
int pthread_barrier_init(pthread_barrier_t* p, const pthread_barrierattr_t* a, unsigned n) { struct barrier* b = (void*)p; (void)a; b->want = n; b->here = b->round = 0; return 0; }
int pthread_barrier_wait(pthread_barrier_t* p) {
  struct barrier* b = (void*)p;
  unsigned round = __atomic_load_n(&b->round, __ATOMIC_ACQUIRE);
  if (__atomic_add_fetch(&b->here, 1, __ATOMIC_ACQ_REL) == b->want) { __atomic_store_n(&b->here, 0, __ATOMIC_RELAXED); __atomic_add_fetch(&b->round, 1, __ATOMIC_RELEASE); return PTHREAD_BARRIER_SERIAL_THREAD; }
  while (__atomic_load_n(&b->round, __ATOMIC_ACQUIRE) == round) sched_yield();
  return 0;
}
