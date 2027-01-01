/* Locks, condition variables, once, thread data, semaphores, futex. */
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdlib.h>
#include <string.h>
#include <linux/futex.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "../check.h"

static long long now(int clock) { struct timespec t; clock_gettime(clock, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static struct timespec in_ms(int clock, int ms) {
  long long t = now(clock) + ms * 1000000ll;
  struct timespec r = {t / 1000000000, t % 1000000000};
  return r;
}
static void ms(int n) { struct timespec t = {n / 1000, n % 1000 * 1000000l}; nanosleep(&t, NULL); }
static pthread_t start(void* (*f)(void*), void* a) { pthread_t t; if (pthread_create(&t, NULL, f, a)) { puts("FAIL cannot start a thread"); exit(1); } return t; }
static long join(pthread_t t) { void* r; return pthread_join(t, &r) ? -1 : (long)r; }

/* ---- mutex kinds ---- */
static pthread_mutex_t plain = PTHREAD_MUTEX_INITIALIZER, rec = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP, err = PTHREAD_ERRORCHECK_MUTEX_INITIALIZER_NP;
static void* try_it(void* m) { return (void*)(long)pthread_mutex_trylock(m); }
static void* unlock_it(void* m) { return (void*)(long)pthread_mutex_unlock(m); }
static void mutex_kinds(void) {
  CHECK("sizes", sizeof plain == 40 && sizeof(pthread_cond_t) == 48 && sizeof(pthread_rwlock_t) == 56 && sizeof(pthread_once_t) == 4 && sizeof(pthread_attr_t) == 56);
  CHECK("static mutex locks", !pthread_mutex_lock(&plain) && pthread_mutex_trylock(&plain) == EBUSY);
  CHECK("trylock from another thread is busy", join(start(try_it, &plain)) == EBUSY);
  CHECK("unlock", !pthread_mutex_unlock(&plain) && !pthread_mutex_trylock(&plain) && !pthread_mutex_unlock(&plain));
  CHECK("static recursive mutex", !pthread_mutex_lock(&rec) && !pthread_mutex_lock(&rec) && !pthread_mutex_trylock(&rec));
  CHECK("recursive: others are busy", join(start(try_it, &rec)) == EBUSY && join(start(unlock_it, &rec)) == EPERM);
  CHECK("recursive: three unlocks", !pthread_mutex_unlock(&rec) && !pthread_mutex_unlock(&rec) && !pthread_mutex_unlock(&rec) && pthread_mutex_unlock(&rec) == EPERM);
  CHECK("static errorcheck mutex", !pthread_mutex_lock(&err) && pthread_mutex_lock(&err) == EDEADLK && !pthread_mutex_unlock(&err) && pthread_mutex_unlock(&err) == EPERM);
  pthread_mutexattr_t a;
  pthread_mutex_t m;
  int kind = -1;
  memset(&m, 0xaa, sizeof m);
  CHECK("mutexattr", !pthread_mutexattr_init(&a) && !pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE) && !pthread_mutexattr_gettype(&a, &kind) && kind == PTHREAD_MUTEX_RECURSIVE &&
                         pthread_mutexattr_settype(&a, 77) == EINVAL);
  CHECK("mutex_init with it", !pthread_mutex_init(&m, &a) && !pthread_mutex_lock(&m) && !pthread_mutex_lock(&m) && !pthread_mutex_unlock(&m) && !pthread_mutex_unlock(&m) && !pthread_mutex_destroy(&m));
  memset(&m, 0xaa, sizeof m);
  CHECK("mutex_init without", !pthread_mutex_init(&m, NULL) && !pthread_mutex_lock(&m) && pthread_mutex_trylock(&m) == EBUSY && !pthread_mutex_unlock(&m) && !pthread_mutex_destroy(&m));
}

/* ---- many threads, one counter per kind ---- */
#define THREADS 12
#define ROUNDS 20000
static long counter[3];
static void* add(void* p) {
  for (int i = 0; i < ROUNDS; ++i) {
    pthread_mutex_lock(&plain); ++counter[0]; pthread_mutex_unlock(&plain);
    if (i % 4 == 0) { pthread_mutex_lock(&rec); pthread_mutex_lock(&rec); ++counter[1]; pthread_mutex_unlock(&rec); pthread_mutex_unlock(&rec); }
    if (i % 4 == 1) { while (pthread_mutex_trylock(&err)) sched_yield(); ++counter[2]; pthread_mutex_unlock(&err); }
  }
  return p;
}
static void contention(void) {
  pthread_t t[THREADS];
  for (long i = 0; i < THREADS; ++i) t[i] = start(add, (void*)i);
  long sum = 0;
  for (int i = 0; i < THREADS; ++i) sum += join(t[i]);
  CHECK("mutex: nothing lost with 12 threads", counter[0] == THREADS * ROUNDS && counter[1] == THREADS * ROUNDS / 4 && counter[2] == THREADS * ROUNDS / 4);
  CHECK("join gives the results", sum == THREADS * (THREADS - 1) / 2);
}

/* ---- condition variables ---- */
static pthread_mutex_t cm = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cc = PTHREAD_COND_INITIALIZER, full = PTHREAD_COND_INITIALIZER;
static int waiting, awake, go, items, produced, consumed;
static void* wait_go(void* p) {
  pthread_mutex_lock(&cm);
  ++waiting;
  while (!go) pthread_cond_wait(&cc, &cm);
  if (go < 1000) --go;
  ++awake;
  pthread_mutex_unlock(&cm);
  return p;
}
static void wait_until(int* what, int value) { for (int ok = 0; !ok;) { pthread_mutex_lock(&cm); ok = *what == value; pthread_mutex_unlock(&cm); if (!ok) ms(1); } }
static void* producer(void* p) {
  for (int i = 0; i < 20000; ++i) {
    pthread_mutex_lock(&cm);
    while (items == 8) pthread_cond_wait(&full, &cm);
    ++items; ++produced;
    pthread_cond_signal(&cc);
    pthread_mutex_unlock(&cm);
  }
  return p;
}
static void* consumer(void* p) {
  for (int i = 0; i < 20000; ++i) {
    pthread_mutex_lock(&cm);
    while (!items) {
      struct timespec t = in_ms(CLOCK_REALTIME, 500);
      pthread_cond_timedwait(&cc, &cm, &t);
    }
    --items; ++consumed;
    pthread_mutex_unlock(&cm);
    pthread_cond_signal(&full); /* outside the lock on purpose */
  }
  return p;
}
static void conditions(void) {
  pthread_t t[8];
  for (int i = 0; i < 8; ++i) t[i] = start(wait_go, NULL);
  wait_until(&waiting, 8);
  pthread_mutex_lock(&cm); go = 1; pthread_cond_signal(&cc); pthread_mutex_unlock(&cm);
  wait_until(&awake, 1);
  ms(20);
  pthread_mutex_lock(&cm); CHECK("signal wakes one", awake == 1); pthread_mutex_unlock(&cm);
  pthread_mutex_lock(&cm); go = 1000; pthread_cond_broadcast(&cc); pthread_mutex_unlock(&cm);
  for (int i = 0; i < 8; ++i) join(t[i]);
  CHECK("broadcast wakes the rest", awake == 8);
  for (int i = 0; i < 8; ++i) t[i] = start(i & 1 ? producer : consumer, NULL);
  for (int i = 0; i < 8; ++i) join(t[i]);
  CHECK("80000 items through a queue of 8", produced == 80000 && consumed == 80000 && !items);

  for (int clock = 0; clock < 2; ++clock) {
    pthread_condattr_t a;
    pthread_cond_t c;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, clock);
    pthread_cond_init(&c, &a);
    pthread_mutex_lock(&cm);
    struct timespec at = in_ms(clock, 30), past = {1, 0}, bad = {1, 1000000000};
    long long from = now(CLOCK_MONOTONIC);
    int r = pthread_cond_timedwait(&c, &cm, &at);
    long long took = now(CLOCK_MONOTONIC) - from;
    CHECK(clock ? "timedwait, monotonic clock" : "timedwait, real time clock", r == ETIMEDOUT && took >= 29000000 && took < 500000000 && now(clock) >= at.tv_sec * 1000000000ll + at.tv_nsec);
    CHECK("timedwait in the past", pthread_cond_timedwait(&c, &cm, &past) == ETIMEDOUT);
    CHECK("timedwait with a bad time", pthread_cond_timedwait(&c, &cm, &bad) == EINVAL);
    CHECK("the mutex is held again", join(start(try_it, &cm)) == EBUSY);
    pthread_mutex_unlock(&cm);
    pthread_cond_destroy(&c);
  }
}
/* Destroying right after the last waiter was woken; timeouts and signals at the same moment. */
struct box { pthread_mutex_t m; pthread_cond_t c; int ready; };
static void* box_wait(void* p) {
  struct box* b = p;
  pthread_mutex_lock(&b->m);
  while (!b->ready) { struct timespec t = in_ms(CLOCK_REALTIME, 1); pthread_cond_timedwait(&b->c, &b->m, &t); }
  pthread_mutex_unlock(&b->m);
  return NULL;
}
static void short_lives(void) {
  for (int i = 0; i < 200; ++i) {
    struct box* b = calloc(1, sizeof *b);
    pthread_t t[3];
    for (int k = 0; k < 3; ++k) t[k] = start(box_wait, b);
    if (i & 1) ms(1);
    pthread_mutex_lock(&b->m); b->ready = 1; pthread_cond_broadcast(&b->c); pthread_mutex_unlock(&b->m);
    for (int k = 0; k < 3; ++k) join(t[k]);
    pthread_cond_destroy(&b->c);
    memset(b, 0xee, sizeof *b);
    free(b);
  }
  CHECK("600 threads on 200 short-lived objects", 1);
}

/* ---- rwlock ---- */
static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static long rw_a, rw_b, rw_bad;
static void* reader(void* p) { for (int i = 0; i < 20000; ++i) { pthread_rwlock_rdlock(&rw); if (rw_a != rw_b) __sync_fetch_and_add(&rw_bad, 1); pthread_rwlock_unlock(&rw); } return p; }
static void* writer(void* p) { for (int i = 0; i < 5000; ++i) { pthread_rwlock_wrlock(&rw); ++rw_a; ++rw_b; pthread_rwlock_unlock(&rw); } return p; }
static void* rw_try(void* p) { int r = pthread_rwlock_tryrdlock(&rw), w; if (!r) pthread_rwlock_unlock(&rw); w = pthread_rwlock_trywrlock(&rw); if (!w) pthread_rwlock_unlock(&rw); return (void*)(long)(r * 1000 + w); }
static void rwlocks(void) {
  pthread_t t[8];
  for (int i = 0; i < 8; ++i) t[i] = start(i < 5 ? reader : writer, NULL);
  for (int i = 0; i < 8; ++i) join(t[i]);
  CHECK("rwlock: readers never see half a change", !rw_bad && rw_a == 15000 && rw_b == 15000);
  CHECK("rwlock: two readers", !pthread_rwlock_rdlock(&rw) && !pthread_rwlock_rdlock(&rw) && join(start(rw_try, NULL)) == EBUSY);
  CHECK("rwlock: writer excludes", !pthread_rwlock_unlock(&rw) && !pthread_rwlock_unlock(&rw) && !pthread_rwlock_wrlock(&rw) && join(start(rw_try, NULL)) == EBUSY * 1000 + EBUSY && !pthread_rwlock_unlock(&rw));
}

/* ---- once, thread data ---- */
static pthread_once_t once = PTHREAD_ONCE_INIT;
static int once_runs, once_early, gone[2], order_bad;
static pthread_key_t key, again;
static void once_fn(void) { ms(20); ++once_runs; }
static void* once_user(void* p) { pthread_once(&once, once_fn); if (once_runs != 1) once_early = 1; return p; }
static void key_gone(void* p) { __sync_fetch_and_add(&gone[0], 1); pthread_setspecific(again, p); }
static void again_gone(void* p) { __sync_fetch_and_add(&gone[1], 1); if (pthread_getspecific(again)) order_bad = 1; }
static void* key_user(void* p) { if (pthread_getspecific(key)) order_bad = 1; pthread_setspecific(key, p); sched_yield(); return (void*)(long)(pthread_getspecific(key) == p); }
static void once_and_keys(void) {
  pthread_t t[16];
  for (int i = 0; i < 16; ++i) t[i] = start(once_user, NULL);
  for (int i = 0; i < 16; ++i) join(t[i]);
  CHECK("once: one run, everybody waits for it", once_runs == 1 && !once_early);
  CHECK("keys", !pthread_key_create(&again, again_gone) && !pthread_key_create(&key, key_gone) && !pthread_getspecific(key) && key != again);
  long good = 0;
  for (long i = 0; i < 16; ++i) t[i] = start(key_user, (void*)(i + 1));
  for (int i = 0; i < 16; ++i) good += join(t[i]);
  CHECK("each thread has its own value", good == 16);
  CHECK("destructors, also for values set by one", gone[0] == 16 && gone[1] == 16 && !order_bad);
  pthread_setspecific(key, &key);
  CHECK("a new key starts empty", !pthread_key_delete(key) && !pthread_key_create(&key, NULL) && !pthread_getspecific(key) && !pthread_key_delete(key) && pthread_setspecific(9999, NULL) == EINVAL);
}

/* ---- semaphores ---- */
static sem_t sem, done;
static void* sem_user(void* p) { for (int i = 0; i < 5000; ++i) sem_wait(&sem); sem_post(&done); return p; }
static void semaphores(void) {
  int v = -1;
  sem_init(&sem, 0, 2);
  sem_init(&done, 0, 0);
  CHECK("semaphore counts", !sem_trywait(&sem) && !sem_wait(&sem) && sem_trywait(&sem) == -1 && errno == EAGAIN && !sem_getvalue(&sem, &v) && v == 0);
  struct timespec at = in_ms(CLOCK_REALTIME, 20);
  CHECK("semaphore times out", sem_timedwait(&sem, &at) == -1 && errno == ETIMEDOUT);
  pthread_t t[4];
  for (int i = 0; i < 4; ++i) t[i] = start(sem_user, NULL);
  for (int i = 0; i < 20000; ++i) sem_post(&sem);
  for (int i = 0; i < 4; ++i) sem_wait(&done);
  for (int i = 0; i < 4; ++i) join(t[i]);
  CHECK("20000 posts, 20000 waits", !sem_getvalue(&sem, &v) && v == 0);
}

/* ---- futex, as the client's C++ library uses it ---- */
static int word, sleepers;
static long futex(int* w, int op, int v, const struct timespec* t, int bits) { return syscall(SYS_futex, w, op, v, t, NULL, bits); }
static void* futex_user(void* bits) {
  __sync_fetch_and_add(&sleepers, 1);
  long r = 0;
  while (!__atomic_load_n(&word, __ATOMIC_SEQ_CST)) r = bits ? futex(&word, FUTEX_WAIT_BITSET_PRIVATE, 0, NULL, (int)(long)bits) : futex(&word, FUTEX_WAIT, 0, NULL, 0);
  return (void*)r;
}
static int wake_all(int op, int bits, int want) { int n = 0; for (int i = 0; i < 2000 && n < want; ++i) { n += (int)futex(&word, op, INT_MAX, NULL, bits); ms(1); } return n; }
static int turn_word;
static void* ping(void* p) {
  int me = (int)(long)p;
  for (int i = 0; i < 5000; ++i) {
    int v;
    while ((v = __atomic_load_n(&turn_word, __ATOMIC_SEQ_CST)) % 2 != me) futex(&turn_word, FUTEX_WAIT_PRIVATE, v, NULL, 0);
    __atomic_store_n(&turn_word, v + 1, __ATOMIC_SEQ_CST);
    futex(&turn_word, FUTEX_WAKE_PRIVATE, 1, NULL, 0);
  }
  return NULL;
}
static void futexes(void) {
  struct timespec t = {0, 20000000}, bad = {0, -1};
  int idle = 0;
  CHECK("futex: value differs", futex(&idle, FUTEX_WAIT, 1, NULL, 0) == -1 && errno == EAGAIN);
  long long from = now(CLOCK_MONOTONIC);
  CHECK("futex: times out", futex(&idle, FUTEX_WAIT_PRIVATE, 0, &t, 0) == -1 && errno == ETIMEDOUT && now(CLOCK_MONOTONIC) - from >= 19000000);
  t = in_ms(CLOCK_MONOTONIC, 20);
  CHECK("futex: until a moment", futex(&idle, FUTEX_WAIT_BITSET_PRIVATE, 0, &t, -1) == -1 && errno == ETIMEDOUT);
  t = in_ms(CLOCK_REALTIME, 20);
  CHECK("futex: until a moment, real time", futex(&idle, FUTEX_WAIT_BITSET_PRIVATE | FUTEX_CLOCK_REALTIME, 0, &t, -1) == -1 && errno == ETIMEDOUT);
  CHECK("futex: bad time", futex(&idle, FUTEX_WAIT, 0, &bad, 0) == -1 && errno == EINVAL);
  CHECK("futex: nobody to wake", futex(&idle, FUTEX_WAKE, 1, NULL, 0) == 0);
  pthread_t p[4];
  for (int i = 0; i < 4; ++i) p[i] = start(futex_user, NULL);
  while (__atomic_load_n(&sleepers, __ATOMIC_SEQ_CST) != 4) ms(1);
  ms(50);
  __atomic_store_n(&word, 1, __ATOMIC_SEQ_CST);
  CHECK("futex: wake tells how many", wake_all(FUTEX_WAKE, 0, 4) == 4);
  for (int i = 0; i < 4; ++i) join(p[i]);
  word = sleepers = 0;
  for (long i = 0; i < 4; ++i) p[i] = start(futex_user, (void*)(i & 1 ? 1l : 2l));
  while (__atomic_load_n(&sleepers, __ATOMIC_SEQ_CST) != 4) ms(1);
  ms(50);
  __atomic_store_n(&word, 1, __ATOMIC_SEQ_CST);
  CHECK("futex: only the matching bits", futex(&word, FUTEX_WAKE_BITSET_PRIVATE, INT_MAX, NULL, 1) == 2 && futex(&word, FUTEX_WAKE_BITSET_PRIVATE, INT_MAX, NULL, 2) == 2);
  for (int i = 0; i < 4; ++i) join(p[i]);
  p[0] = start(ping, (void*)0l);
  p[1] = start(ping, (void*)1l);
  join(p[0]); join(p[1]);
  CHECK("futex: 10000 turns", turn_word == 10000);
}

static void speed(void) { /* to stderr: the numbers differ */
  long long a = now(CLOCK_MONOTONIC);
  for (int i = 0; i < 1000000; ++i) { pthread_mutex_lock(&plain); pthread_mutex_unlock(&plain); }
  long long b = now(CLOCK_MONOTONIC), x = 0;
  for (int i = 0; i < 1000000; ++i) x += now(i & 1);
  long long c = now(CLOCK_MONOTONIC);
#ifndef CONSOLE /* one file for both outputs there */
  fprintf(stderr, "lock+unlock %.1f ns, clock_gettime %.1f ns (%d)\n", (b - a) / 1e6, (c - b) / 1e6, (int)(x & 1));
#endif
  CHECK("lock+unlock and clock_gettime under 1000 ns each", b - a < 1000000000 && c - b < 1000000000);
}

int main(void) {
  mutex_kinds();
  contention();
  conditions();
  short_lives();
  rwlocks();
  once_and_keys();
  semaphores();
  futexes();
  speed();
  return CHECK_END();
}
