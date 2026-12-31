// SPDX-License-Identifier: GPL-3.0-or-later
/* Creating and ending threads, thread-specific data, syscall(). */
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#ifndef __linux__
#include <pthread_np.h>
#endif
#include <stdarg.h>
#include <string.h>
#include "core.h"
#include "threads.h"

void core_run_thread_exit(struct guest_thread* t); /* C++ thread_local destructors */
int ps5_getentropy(void* buffer, size_t n);

/* ---- list of threads ---- */
enum { JOINABLE, DETACHED, ENDED };
static uint32_t g_list_lock;
static struct thr* g_list;
static int g_tids; /* the first thread has the process id, the others follow */

static void list_add(struct thr* t, int first) {
  low_lock(&g_list_lock);
  t->tid = host_getpid() + (first ? 0 : ++g_tids);
  t->next = g_list;
  if (g_list) g_list->prev = t;
  g_list = t;
  low_unlock(&g_list_lock);
}
static void list_remove(struct thr* t) {
  low_lock(&g_list_lock);
  if (t->prev) t->prev->next = t->next; else g_list = t->next;
  if (t->next) t->next->prev = t->prev;
  low_unlock(&g_list_lock);
}
static struct thr* thr_new(void) {
  struct thr* t = ps5_calloc(1, sizeof *t);
  if (!t) core_die("no memory for a thread");
  return t;
}
/* A thread that was not made by pthread_create: the first one, or one of the system's in a callback. */
struct thr* thr_self_slow(void) {
  struct thr* t = thr_new();
  t->host = (void*)pthread_self();
  t->state = DETACHED;
  list_add(t, 0);
  guest_self()->threads_private[0] = t;
  return t;
}
void threads_program_starts(void) {
  struct thr* t = guest_self()->threads_private[0];
  if (!t) t = thr_self();
  t->tid = host_getpid();
}
int thr_signal(int tid, int sig) {
  if (tid == thr_self()->tid) return signal_self(sig);
  int host = -1, r = LINUX_ESRCH;
#define X(name, linux_nr, console) if (sig == linux_nr) host = console;
  LINUX_SIGNAL_LIST(X)
#undef X
  if (!sig) host = 0;
  low_lock(&g_list_lock); /* a thread in the list cannot end meanwhile */
  for (struct thr* t = g_list; t; t = t->next)
    if (t->tid == tid && t->host) r = host < 0 ? LINUX_EINVAL : linux_errno(pthread_kill((pthread_t)t->host, host));
  low_unlock(&g_list_lock);
  return r;
}

/* ---- thread-specific data. use: odd = in use; a value counts only if its number matches ---- */
static struct { uint32_t use; void (*destroy)(void*); } g_keys[LINUX_KEYS_MAX];

int ps5_pthread_key_create(linux_key_t* key, void (*destroy)(void*)) {
  for (uint32_t i = 0; i < LINUX_KEYS_MAX; ++i) {
    uint32_t u = __atomic_load_n(&g_keys[i].use, __ATOMIC_ACQUIRE);
    if ((u & 1) || !__atomic_compare_exchange_n(&g_keys[i].use, &u, u + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) continue;
    g_keys[i].destroy = destroy;
    *key = i;
    return 0;
  }
  return LINUX_EAGAIN;
}
int ps5___pthread_key_create(linux_key_t* key, void (*destroy)(void*)) { return ps5_pthread_key_create(key, destroy); }
int ps5_pthread_key_delete(linux_key_t key) {
  if (key >= LINUX_KEYS_MAX) return LINUX_EINVAL;
  uint32_t u = __atomic_load_n(&g_keys[key].use, __ATOMIC_ACQUIRE);
  return (u & 1) && __atomic_compare_exchange_n(&g_keys[key].use, &u, u + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED) ? 0 : LINUX_EINVAL;
}
void* ps5_pthread_getspecific(linux_key_t key) {
  if (key >= LINUX_KEYS_MAX) return NULL;
  struct thr* t = thr_self();
  return t->keys[key].use == __atomic_load_n(&g_keys[key].use, __ATOMIC_RELAXED) ? t->keys[key].value : NULL;
}
int ps5_pthread_setspecific(linux_key_t key, const void* value) {
  if (key >= LINUX_KEYS_MAX) return LINUX_EINVAL;
  uint32_t u = __atomic_load_n(&g_keys[key].use, __ATOMIC_RELAXED);
  if (!(u & 1)) return LINUX_EINVAL;
  struct thr* t = thr_self();
  t->keys[key].use = u;
  t->keys[key].value = (void*)value;
  return 0;
}
static void run_key_destructors(struct thr* t) {
  int again = 1;
  for (int round = 0; again && round < 4; ++round) { /* PTHREAD_DESTRUCTOR_ITERATIONS */
    again = 0;
    for (uint32_t i = 0; i < LINUX_KEYS_MAX; ++i) {
      void* v = t->keys[i].value;
      if (!v) continue;
      t->keys[i].value = NULL;
      if (t->keys[i].use != __atomic_load_n(&g_keys[i].use, __ATOMIC_ACQUIRE) || !g_keys[i].destroy) continue;
      g_keys[i].destroy(v);
      again = 1;
    }
  }
}

/* ---- start and end ---- */
void threads_thread_ends(void) {
  if (!guest_thread_entered()) return;
  struct thr* t = guest_self()->threads_private[0];
  if (!t) return;
  run_key_destructors(t);
  list_remove(t);
  guest_self()->threads_private[0] = NULL;
  /* A joinable thread's record belongs to pthread_join or pthread_detach from here on. */
  if (__atomic_exchange_n(&t->state, ENDED, __ATOMIC_ACQ_REL) == DETACHED) ps5_free(t);
}
static void thread_done(void) {
  core_run_thread_exit(guest_self()); /* first C++ thread_local objects, then keys, as in glibc */
  threads_thread_ends();
  guest_thread_leave();
}
static void* thread_main(void* arg) {
  struct thr* t = arg;
  if (guest_thread_enter_slow(0)) core_die("no memory for a new thread");
  __atomic_store_n(&t->host, (void*)pthread_self(), __ATOMIC_RELAXED);
  guest_self()->threads_private[0] = t;
  t->result = t->start(t->arg);
  thread_done();
  return NULL;
}

#define PAGE 0x4000u
#define DEFAULT_STACK (8u << 20) /* what the program is told */
#define REAL_DEFAULT (2u << 20)  /* what it gets: stacks take real memory here, 448 MB for everything */
#define OUR_SHARE 0x10000u       /* room for the console's own functions below the program's */

int ps5_pthread_attr_init(struct linux_attr* a) { memset(a, 0, sizeof *a); a->stacksize = DEFAULT_STACK; a->guardsize = 4096; return 0; }
int ps5_pthread_attr_destroy(struct linux_attr* a) { (void)a; return 0; }
int ps5_pthread_attr_getstacksize(const struct linux_attr* a, uint64_t* n) { *n = a->stacksize; return 0; }
int ps5_pthread_attr_setstacksize(struct linux_attr* a, uint64_t n) {
  if (n < 16384) return LINUX_EINVAL;
  a->stacksize = n;
  a->stack_set = 1;
  return 0;
}
int ps5_pthread_attr_setdetachstate(struct linux_attr* a, int d) { if (d != 0 && d != 1) return LINUX_EINVAL; a->detached = d; return 0; }
int ps5_pthread_attr_getdetachstate(const struct linux_attr* a, int* d) { *d = a->detached; return 0; }

int ps5_pthread_create(struct thr** out, const struct linux_attr* a, void* (*start)(void*), void* arg) {
  size_t stack = ((a && a->stack_set ? a->stacksize : REAL_DEFAULT) + OUR_SHARE + PAGE - 1) & ~(size_t)(PAGE - 1);
  struct thr* t = ps5_calloc(1, sizeof *t);
  pthread_attr_t h;
  pthread_t host;
  if (!t || pthread_attr_init(&h)) { ps5_free(t); return LINUX_EAGAIN; }
  int detached = a && a->detached;
  t->start = start;
  t->arg = arg;
  t->state = detached ? DETACHED : JOINABLE;
  int r = pthread_attr_setstacksize(&h, stack);
  if (!r && detached) r = pthread_attr_setdetachstate(&h, PTHREAD_CREATE_DETACHED);
  if (!r) {
    list_add(t, 0);
    *out = t; /* a detached thread may free its record before we return */
    r = pthread_create(&host, &h, thread_main, t);
    if (r) list_remove(t);
    else if (!detached) __atomic_store_n(&t->host, (void*)host, __ATOMIC_RELAXED); /* the thread stores the same */
  }
  pthread_attr_destroy(&h);
  if (!r) return 0;
  core_log("pthread_create failed (error %d, stack %zu KB)", r, stack >> 10);
  ps5_free(t);
  return linux_errno(r) == LINUX_EINVAL ? LINUX_EINVAL : LINUX_EAGAIN;
}
int ps5_pthread_join(struct thr* t, void** result) {
  if (t == thr_self()) return LINUX_EDEADLK;
  if (__atomic_load_n(&t->state, __ATOMIC_ACQUIRE) == DETACHED) return LINUX_EINVAL;
  int r = pthread_join((pthread_t)__atomic_load_n(&t->host, __ATOMIC_RELAXED), NULL);
  if (r) return linux_errno(r);
  if (result) *result = t->result;
  ps5_free(t);
  return 0;
}
int ps5_pthread_detach(struct thr* t) {
  int s = JOINABLE;
  pthread_t host = (pthread_t)t->host; /* t may be gone right after the change */
  if (!__atomic_compare_exchange_n(&t->state, &s, DETACHED, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
    if (s == DETACHED) return LINUX_EINVAL;
    ps5_free(t); /* it has ended already */
  }
  return linux_errno(pthread_detach(host));
}
struct thr* ps5_pthread_self(void) { return thr_self(); }
int ps5_pthread_equal(struct thr* a, struct thr* b) { return a == b; }

_Noreturn void ps5_pthread_exit(void* result) {
  struct thr* t = thr_self();
  int first = t->tid == host_getpid(), me = t->tid;
  t->result = result;
  if (first) { /* the program ends when its other threads have ended */
    core_run_thread_exit(guest_self());
    run_key_destructors(t);
    for (int others = 1; others;) {
      others = 0;
      low_lock(&g_list_lock);
      for (struct thr* o = g_list; o; o = o->next) others += o->tid != me && o->start;
      low_unlock(&g_list_lock);
      if (others) host_wait(&(uint32_t){0}, 0, 5000000);
    }
    ps5_exit(0);
  }
  thread_done();
  pthread_exit(NULL);
}

/* ---- priorities and names ---- */
#ifndef __linux__
int scePthreadSetprio(pthread_t thread, int priority); /* 256 (first) .. 767, apps start with 700 */
#endif
int ps5_pthread_setschedparam(struct thr* t, int policy, const struct linux_sched_param* p) {
  int n = p->sched_priority;
  if (policy == LINUX_SCHED_OTHER ? n != 0 : (policy != LINUX_SCHED_FIFO && policy != LINUX_SCHED_RR) || n < 1 || n > 99) return LINUX_EINVAL;
#ifndef __linux__
  /* On Linux a real-time thread goes before all normal ones: a little above our other threads. */
  int e = scePthreadSetprio((pthread_t)t->host, policy == LINUX_SCHED_OTHER ? 700 : n > 50 ? 640 : 690 - n);
  if (e) { CORE_LOG_ONCE("thread priority refused (%#x)", e); return LINUX_EPERM; }
#endif
  t->policy = policy;
  t->priority = n;
  return 0;
}
int ps5_pthread_getschedparam(struct thr* t, int* policy, struct linux_sched_param* p) { *policy = t->policy; p->sched_priority = t->priority; return 0; }
int ps5_pthread_setname_np(struct thr* t, const char* name) {
  if (strlen(name) > 15) return LINUX_ERANGE;
  strcpy(t->name, name);
#ifndef __linux__
  pthread_set_name_np((pthread_t)t->host, name);
#endif
  return 0;
}
int ps5_pthread_getname_np(struct thr* t, char* name, size_t n) {
  if (n < strlen(t->name) + 1) return LINUX_ERANGE;
  strcpy(name, t->name);
  return 0;
}
int ps5_sched_yield(void) { host_yield(); return 0; }

/* ---- syscall(): only what the client and libcrypto ask for ---- */
static long futex(uint32_t* word, int op, uint32_t value, const struct linux_timespec* t, uint32_t bits) {
  int clock = op & LINUX_FUTEX_CLOCK_REALTIME ? LINUX_CLOCK_REALTIME : LINUX_CLOCK_MONOTONIC;
  int64_t ns = -1;
  switch (op & 0x7f) { /* private or not is the same: there is only one process */
    case LINUX_FUTEX_WAIT:
      if (t && (t->tv_sec < 0 || t->tv_nsec < 0 || t->tv_nsec >= 1000000000)) return -LINUX_EINVAL;
      if (t) ns = t->tv_sec > 1000000000 ? INT64_MAX / 4 : t->tv_sec * 1000000000 + t->tv_nsec; /* a duration */
      return futex_wait(word, value, ~0u, ns);
    case LINUX_FUTEX_WAIT_BITSET: /* a point in time */
      if (t && (ns = clock_until(clock, t)) < 0) return -LINUX_EINVAL;
      return futex_wait(word, value, bits, ns);
    case LINUX_FUTEX_WAKE: return futex_wake(word, (int)value, ~0u);
    case LINUX_FUTEX_WAKE_BITSET: return futex_wake(word, (int)value, bits);
  }
  CORE_LOG_ONCE("futex operation %d refused", op);
  return -LINUX_ENOSYS;
}
int ps5_clock_gettime(int clock, struct linux_timespec* t);

long ps5_syscall(long n, long a, long b, long c, long d, long e, long f) {
  long r;
  (void)e;
  switch (n) {
    case LINUX_SYS_gettid: return thr_self()->tid;
    case LINUX_SYS_futex: r = futex((uint32_t*)a, (int)b, (uint32_t)c, (const struct linux_timespec*)d, (uint32_t)f); break;
    case LINUX_SYS_getpid: return host_getpid();
    case LINUX_SYS_sched_yield: host_yield(); return 0;
    case LINUX_SYS_clock_gettime: return ps5_clock_gettime((int)a, (struct linux_timespec*)b);
    case LINUX_SYS_tgkill: r = a == host_getpid() ? -thr_signal((int)b, (int)c) : -LINUX_ESRCH; break;
    case LINUX_SYS_getrandom: { /* getentropy gives 256 bytes at a time */
      if (c & ~3l) { r = -LINUX_EINVAL; break; }
      for (long done = 0; done < b; done += 256)
        if (ps5_getentropy((char*)a + done, (size_t)(b - done > 256 ? 256 : b - done))) return -1;
      return b;
    }
    default: {
      static uint8_t told[512];
      if (n < 0 || n >= 512 || !__atomic_exchange_n(&told[n], 1, __ATOMIC_RELAXED)) core_log("system call %ld refused", n);
      r = -LINUX_ENOSYS;
    }
  }
  if (r >= 0) return r;
  guest_set_errno((int)-r);
  return -1;
}
