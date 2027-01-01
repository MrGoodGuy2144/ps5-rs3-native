// SPDX-License-Identifier: GPL-3.0-or-later
/* Mutexes, condition variables, rwlocks, once, semaphores and futex. They live
 * completely inside the program's own objects, so static initialisers (all zero)
 * need no setup and an uncontended lock is one atomic instruction. */
#include <string.h>
#include "threads.h"

#define LOAD(p) __atomic_load_n(p, __ATOMIC_ACQUIRE)
#define SWAP(p, v) __atomic_exchange_n(p, v, __ATOMIC_ACQ_REL)
#define likely(x) __builtin_expect(!!(x), 1)
static inline int cas(uint32_t* p, uint32_t from, uint32_t to) {
  return __atomic_compare_exchange_n(p, &from, to, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
}

/* ---- the basic lock: 0 free, 1 held, 2 held and someone may sleep ---- */
__attribute__((noinline)) static void lock_slow(uint32_t* l) {
  for (int i = 0; i < 100; ++i) { /* most locks are held for a few instructions only */
    if (__atomic_load_n(l, __ATOMIC_RELAXED) == 0 && cas(l, 0, 1)) return;
    __builtin_ia32_pause();
  }
  while (SWAP(l, 2) != 0) host_wait(l, 2, -1);
}
static inline void lock(uint32_t* l) { if (!likely(cas(l, 0, 1))) lock_slow(l); }
static inline void unlock(uint32_t* l) { if (!likely(SWAP(l, 0) != 2)) host_wake(l, 1); }
void low_lock(uint32_t* l) { lock(l); }
void low_unlock(uint32_t* l) { unlock(l); }

/* ---- waiters, on their own stacks: used by condition variables and futex ---- */
struct waiter { struct waiter *next, *prev; uint32_t woken; uint32_t bits; const void* word; };
struct queue { struct waiter *head, *tail; };
static void q_add(struct queue* q, struct waiter* w) {
  w->next = NULL;
  w->prev = q->tail;
  if (q->tail) q->tail->next = w; else q->head = w;
  __atomic_store_n(&q->tail, w, __ATOMIC_RELEASE);
}
static void q_remove(struct queue* q, struct waiter* w) {
  if (w->prev) w->prev->next = w->next; else q->head = w->next;
  if (w->next) w->next->prev = w->prev; else __atomic_store_n(&q->tail, w->prev, __ATOMIC_RELEASE);
}
/* After q_remove, under the queue's lock (a waiter that times out checks `woken` under it).
 * Its stack may be gone after the store; a late wake of that address is harmless. */
static void wake_waiter(struct waiter* w) {
  uint32_t* word = &w->woken;
  __atomic_store_n(word, 1, __ATOMIC_RELEASE);
  host_wake(word, 1);
}

/* ---- pthread_mutex ---- */
static int kind_ok(int k) { return k >= 0 && k <= 3; }

int ps5_pthread_mutex_init(struct linux_mutex* m, const linux_mutexattr_t* attr) {
  int kind = attr ? *attr & 0xff : 0;
  if (!kind_ok(kind)) return LINUX_EINVAL;
  memset(m, 0, sizeof *m);
  m->kind = kind;
  return 0;
}
int ps5_pthread_mutex_destroy(struct linux_mutex* m) {
  if (LOAD(&m->lock)) return LINUX_EBUSY;
  m->kind = -1;
  return 0;
}
/* Recursive and errorcheck: is the caller the owner already? */
static int mutex_again(struct linux_mutex* m, int me) {
  if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) != me) return -1;
  if (m->kind == LINUX_MUTEX_ERRORCHECK) return LINUX_EDEADLK;
  if (m->count == UINT32_MAX) return LINUX_EAGAIN;
  ++m->count;
  return 0;
}
int ps5_pthread_mutex_lock(struct linux_mutex* m) {
  if (likely(m->kind == 0)) { lock(&m->lock); return 0; }
  if (m->kind == LINUX_MUTEX_ADAPTIVE) { lock(&m->lock); return 0; }
  if (!kind_ok(m->kind)) return LINUX_EINVAL;
  int me = thr_self()->tid, r = mutex_again(m, me);
  if (r >= 0) return r;
  lock(&m->lock);
  m->count = 1;
  __atomic_store_n(&m->owner, me, __ATOMIC_RELAXED);
  return 0;
}
int ps5_pthread_mutex_trylock(struct linux_mutex* m) {
  if (m->kind == 0 || m->kind == LINUX_MUTEX_ADAPTIVE) return cas(&m->lock, 0, 1) ? 0 : LINUX_EBUSY;
  if (!kind_ok(m->kind)) return LINUX_EINVAL;
  int me = thr_self()->tid;
  if (m->kind == LINUX_MUTEX_RECURSIVE) { int r = mutex_again(m, me); if (r >= 0) return r; }
  if (!cas(&m->lock, 0, 1)) return LINUX_EBUSY;
  m->count = 1;
  __atomic_store_n(&m->owner, me, __ATOMIC_RELAXED);
  return 0;
}
int ps5_pthread_mutex_unlock(struct linux_mutex* m) {
  if (likely(m->kind == 0) || m->kind == LINUX_MUTEX_ADAPTIVE) { unlock(&m->lock); return 0; }
  if (!kind_ok(m->kind)) return LINUX_EINVAL;
  if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) != thr_self()->tid) return LINUX_EPERM;
  if (--m->count) return 0;
  __atomic_store_n(&m->owner, 0, __ATOMIC_RELAXED);
  unlock(&m->lock);
  return 0;
}
int ps5_pthread_mutexattr_init(linux_mutexattr_t* a) { *a = 0; return 0; }
int ps5_pthread_mutexattr_destroy(linux_mutexattr_t* a) { (void)a; return 0; }
int ps5_pthread_mutexattr_settype(linux_mutexattr_t* a, int kind) { if (!kind_ok(kind)) return LINUX_EINVAL; *a = kind; return 0; }
int ps5_pthread_mutexattr_gettype(const linux_mutexattr_t* a, int* kind) { *kind = *a & 0xff; return 0; }

/* ---- pthread_cond: a queue of waiters, so exactly the oldest one wakes ---- */
static struct queue* cond_queue(struct linux_cond* c) { return (struct queue*)&c->head; }

int ps5_pthread_cond_init(struct linux_cond* c, const linux_condattr_t* attr) {
  memset(c, 0, sizeof *c);
  if (attr) c->clock = (uint32_t)*attr;
  return 0;
}
/* Woken threads may still be on their way out of the object: wait for them, as glibc does. */
int ps5_pthread_cond_destroy(struct linux_cond* c) {
  while (LOAD(&c->inside)) host_yield();
  return 0;
}
static int cond_wait(struct linux_cond* c, struct linux_mutex* m, int clock, const struct linux_timespec* at) {
  if (at && (at->tv_nsec < 0 || at->tv_nsec >= 1000000000)) return LINUX_EINVAL;
  struct waiter w = {0};
  __atomic_fetch_add(&c->inside, 1, __ATOMIC_ACQ_REL);
  lock(&c->lock);
  q_add(cond_queue(c), &w);
  unlock(&c->lock);
  int r = ps5_pthread_mutex_unlock(m), late = 0;
  if (r) late = 1; /* not the owner: leave the queue again */
  while (!late && !LOAD(&w.woken)) {
    int64_t ns = at ? clock_until(clock, at) : -1;
    if (at && ns <= 0) late = 1;
    else host_wait(&w.woken, 0, ns);
  }
  if (late) {
    lock(&c->lock);
    if (LOAD(&w.woken)) late = 0; else q_remove(cond_queue(c), &w);
    unlock(&c->lock);
  }
  __atomic_fetch_sub(&c->inside, 1, __ATOMIC_ACQ_REL); /* c may be gone from here on */
  if (r) return r;
  r = ps5_pthread_mutex_lock(m);
  return r ? r : late ? LINUX_ETIMEDOUT : 0;
}
int ps5_pthread_cond_wait(struct linux_cond* c, struct linux_mutex* m) { return cond_wait(c, m, 0, NULL); }
int ps5_pthread_cond_timedwait(struct linux_cond* c, struct linux_mutex* m, const struct linux_timespec* at) {
  return cond_wait(c, m, (int)c->clock, at);
}
int ps5_pthread_cond_clockwait(struct linux_cond* c, struct linux_mutex* m, int clock, const struct linux_timespec* at) {
  if (clock != LINUX_CLOCK_REALTIME && clock != LINUX_CLOCK_MONOTONIC) return LINUX_EINVAL;
  return cond_wait(c, m, clock, at);
}
static int cond_wake(struct linux_cond* c, int all) {
  if (!__atomic_load_n(&c->tail, __ATOMIC_SEQ_CST)) return 0;
  __atomic_fetch_add(&c->inside, 1, __ATOMIC_ACQ_REL); /* a woken thread may destroy the object at once */
  lock(&c->lock);
  struct queue* q = cond_queue(c);
  for (struct waiter* w; (w = q->head);) {
    q_remove(q, w);
    wake_waiter(w);
    if (!all) break;
  }
  unlock(&c->lock);
  __atomic_fetch_sub(&c->inside, 1, __ATOMIC_ACQ_REL);
  return 0;
}
int ps5_pthread_cond_signal(struct linux_cond* c) { return cond_wake(c, 0); }
int ps5_pthread_cond_broadcast(struct linux_cond* c) { return cond_wake(c, 1); }
int ps5_pthread_condattr_init(linux_condattr_t* a) { *a = 0; return 0; }
int ps5_pthread_condattr_destroy(linux_condattr_t* a) { (void)a; return 0; }
int ps5_pthread_condattr_setclock(linux_condattr_t* a, int clock) {
  if (clock != LINUX_CLOCK_REALTIME && clock != LINUX_CLOCK_MONOTONIC) return LINUX_EINVAL;
  *a = clock;
  return 0;
}

/* ---- pthread_rwlock: number of readers, or WRITER; WAITING = someone may sleep ---- */
#define WRITER 0x80000000u
#define WAITING 0x40000000u
int ps5_pthread_rwlock_init(struct linux_rwlock* l, const void* attr) { (void)attr; memset(l, 0, sizeof *l); return 0; }
int ps5_pthread_rwlock_destroy(struct linux_rwlock* l) { return LOAD(&l->state) ? LINUX_EBUSY : 0; }

static int rw_take(struct linux_rwlock* l, int write, int try) {
  for (int spin = 0;;) {
    uint32_t s = LOAD(&l->state);
    if (write ? !(s & ~WAITING) : !(s & WRITER)) {
      if (!cas(&l->state, s, write ? s | WRITER : s + 1)) continue;
      if (write) __atomic_store_n(&l->writer, thr_self()->tid, __ATOMIC_RELAXED);
      return 0;
    }
    if (try) return LINUX_EBUSY;
    if ((s & WRITER) && __atomic_load_n(&l->writer, __ATOMIC_RELAXED) == thr_self()->tid) return LINUX_EDEADLK;
    if (++spin < 100) { __builtin_ia32_pause(); continue; }
    if ((s & WAITING) || cas(&l->state, s, s | WAITING)) host_wait(&l->state, s | WAITING, -1);
  }
}
int ps5_pthread_rwlock_rdlock(struct linux_rwlock* l) { return rw_take(l, 0, 0); }
int ps5_pthread_rwlock_wrlock(struct linux_rwlock* l) { return rw_take(l, 1, 0); }
int ps5_pthread_rwlock_tryrdlock(struct linux_rwlock* l) { return rw_take(l, 0, 1); }
int ps5_pthread_rwlock_trywrlock(struct linux_rwlock* l) { return rw_take(l, 1, 1); }
int ps5_pthread_rwlock_unlock(struct linux_rwlock* l) {
  uint32_t s = LOAD(&l->state), to;
  if (s & WRITER) __atomic_store_n(&l->writer, 0, __ATOMIC_RELAXED);
  do {
    if (!(s & ~WAITING)) return LINUX_EPERM; /* nobody holds it */
    to = s & WRITER ? 0 : s - 1;
    if (to == WAITING) to = 0;
  } while (!__atomic_compare_exchange_n(&l->state, &s, to, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE));
  if (!to && (s & WAITING)) host_wake(&l->state, INT32_MAX);
  return 0;
}

/* ---- pthread_once: 0 never, 1 running, 3 running and someone sleeps, 2 done (as in glibc) ---- */
int ps5_pthread_once(linux_once_t* once, void (*fn)(void)) {
  uint32_t* o = (uint32_t*)once;
  for (;;) {
    uint32_t s = LOAD(o);
    if (likely(s == 2)) return 0;
    if (s == 0) {
      if (!cas(o, 0, 1)) continue;
      fn();
      if (SWAP(o, 2) == 3) host_wake(o, INT32_MAX);
      return 0;
    }
    if (s == 3 || cas(o, 1, 3)) host_wait(o, 3, -1);
  }
}

/* ---- semaphores ---- */
static int fail(int e) { guest_set_errno(e); return -1; }
int ps5_sem_init(struct linux_sem* s, int shared, unsigned value) {
  if (value > INT32_MAX) return fail(LINUX_EINVAL);
  if (shared) return fail(LINUX_ENOSYS);
  memset(s, 0, sizeof *s);
  s->value = value;
  return 0;
}
int ps5_sem_destroy(struct linux_sem* s) { (void)s; return 0; }
int ps5_sem_trywait(struct linux_sem* s) {
  for (uint32_t v = LOAD(&s->value); v;)
    if (__atomic_compare_exchange_n(&s->value, &v, v - 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 0;
  return fail(LINUX_EAGAIN);
}
static int sem_take(struct linux_sem* s, const struct linux_timespec* at) {
  int e = guest_self()->guest_errno;
  while (ps5_sem_trywait(s)) {
    int64_t ns = -1;
    if (at) {
      if (at->tv_nsec < 0 || at->tv_nsec >= 1000000000) return fail(LINUX_EINVAL);
      if ((ns = clock_until(LINUX_CLOCK_REALTIME, at)) <= 0) return fail(LINUX_ETIMEDOUT);
    }
    __atomic_fetch_add(&s->waiters, 1, __ATOMIC_SEQ_CST);
    int r = host_wait(&s->value, 0, ns);
    __atomic_fetch_sub(&s->waiters, 1, __ATOMIC_SEQ_CST);
    if (r == LINUX_EINTR) return fail(LINUX_EINTR);
  }
  guest_set_errno(e);
  return 0;
}
int ps5_sem_wait(struct linux_sem* s) { return sem_take(s, NULL); }
int ps5_sem_timedwait(struct linux_sem* s, const struct linux_timespec* at) { return sem_take(s, at); }
int ps5_sem_post(struct linux_sem* s) {
  uint32_t v = LOAD(&s->value);
  do if (v == INT32_MAX) return fail(LINUX_EOVERFLOW);
  while (!__atomic_compare_exchange_n(&s->value, &v, v + 1, 0, __ATOMIC_SEQ_CST, __ATOMIC_ACQUIRE));
  if (__atomic_load_n(&s->waiters, __ATOMIC_SEQ_CST)) host_wake(&s->value, 1);
  return 0;
}
int ps5_sem_getvalue(struct linux_sem* s, int* value) { *value = (int)LOAD(&s->value); return 0; }

/* ---- futex, with our own table of waiters: the console's call cannot say how many it woke
 * and knows no bit sets ---- */
#define BUCKETS 256
static struct bucket { uint32_t lock; struct queue q; } __attribute__((aligned(64))) g_futex[BUCKETS];
static struct bucket* bucket(const void* word) { return &g_futex[((uintptr_t)word >> 2) * 0x9e3779b97f4a7c15ull >> 56]; }

int guest_futex_wait(uint32_t* word, uint32_t value, uint32_t bits, int64_t ns) {
  if (!bits) return -LINUX_EINVAL;
  struct waiter w = {.bits = bits, .word = word};
  struct bucket* b = bucket(word);
  int64_t end = ns >= 0 ? clock_ns(LINUX_CLOCK_MONOTONIC) + ns : 0;
  lock(&b->lock);
  if (__atomic_load_n(word, __ATOMIC_SEQ_CST) != value) { unlock(&b->lock); return -LINUX_EAGAIN; }
  q_add(&b->q, &w);
  unlock(&b->lock);
  int r = 0;
  while (!r && !LOAD(&w.woken)) {
    int64_t left = -1;
    if (ns >= 0 && (left = end - clock_ns(LINUX_CLOCK_MONOTONIC)) <= 0) r = LINUX_ETIMEDOUT;
    else if (host_wait(&w.woken, 0, left) == LINUX_EINTR) r = LINUX_EINTR;
  }
  if (!r) return 0;
  lock(&b->lock);
  if (LOAD(&w.woken)) r = 0; else q_remove(&b->q, &w);
  unlock(&b->lock);
  return -r;
}
int guest_futex_wake(uint32_t* word, int count, uint32_t bits) {
  if (!bits) return -LINUX_EINVAL;
  struct bucket* b = bucket(word);
  int n = 0;
  lock(&b->lock);
  for (struct waiter *w = b->q.head, *next; w && n < count; w = next) {
    next = w->next;
    if (w->word != word || !(w->bits & bits)) continue;
    q_remove(&b->q, w);
    wake_waiter(w);
    ++n;
  }
  unlock(&b->lock);
  return n;
}
