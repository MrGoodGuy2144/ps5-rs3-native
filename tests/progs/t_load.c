/* 40 threads as the client makes them (1 MB stacks, 64 KB signal stacks), all busy at once:
 * locks, conditions, thread data, thread variables, memory, clocks, signals, sleeping, sockets. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include "../check.h"
#define N 40
static pthread_mutex_t lock[4], all = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static pthread_rwlock_t rw = PTHREAD_RWLOCK_INITIALIZER;
static pthread_key_t key;
static long shared[4], destroyed, signals_seen, ready, bad[12];
static int tids[N], turn, start_now;
static __thread char mine[4096];
static __thread int my_signals;
static __thread long my_stack_low, my_stack_high;

static long long now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static void key_gone(void* p) { free(p); __sync_fetch_and_add(&destroyed, 1); }
static void on_usr(int n) {
  char here;
  if (n != SIGUSR1 || (long)&here < my_stack_low || (long)&here >= my_stack_high) __sync_fetch_and_add(&bad[0], 1);
  ++my_signals;
  __sync_fetch_and_add(&signals_seen, 1);
}
static __attribute__((noinline)) int deep(int kb) { volatile char b[1024]; memset((void*)b, kb, sizeof b); int r = kb ? deep(kb - 1) : 0; return r + (b[7] == (char)kb ? 0 : 1); }

static void* work(void* arg) {
  int id = (int)(long)arg;
  unsigned seed = (unsigned)id * 7919 + 1;
  stack_t ss = {.ss_sp = malloc(65536), .ss_size = 65536}, off = {.ss_flags = SS_DISABLE};
  my_stack_low = (long)ss.ss_sp;
  my_stack_high = my_stack_low + 65536;
  if (sigaltstack(&ss, NULL)) bad[1]++;
  tids[id] = (int)syscall(SYS_gettid);
  char* own = malloc(64);
  sprintf(own, "thread %d", id);
  pthread_setspecific(key, own);
  memset(mine, id + 1, sizeof mine);
  if (deep(700)) bad[2]++; /* most of the 1 MB */
  pthread_mutex_lock(&all);
  ++ready;
  pthread_cond_broadcast(&changed);
  while (!start_now) pthread_cond_wait(&changed, &all);
  pthread_mutex_unlock(&all);
  int pair[2] = {-1, -1};
  if (id % 4 == 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, pair)) bad[3]++;
  long long last = now();
  for (int i = 0; i < 1500; ++i) {
    int k = (int)(rand_r(&seed) % 4);
    pthread_mutex_lock(&lock[k]); shared[k]++; pthread_mutex_unlock(&lock[k]);
    if (i % 8 == 0) { pthread_rwlock_rdlock(&rw); if (turn < 0) bad[4]++; pthread_rwlock_unlock(&rw); }
    if (i % 100 == 0) { pthread_rwlock_wrlock(&rw); turn = -1; sched_yield(); turn = 1; pthread_rwlock_unlock(&rw); }
    char* m = malloc(100 + i % 3000);
    memset(m, id, 100);
    long long t = now();
    if (t < last) bad[5]++;
    last = t;
    if (i % 50 == 0) { struct timespec s = {0, 50000}; nanosleep(&s, NULL); }
    if (i % 60 == 0) raise(SIGUSR1);
    if (i % 200 == 0) usleep(1000);
    if (pair[0] >= 0) { char c = (char)i, d = 0; if (write(pair[0], &c, 1) != 1 || read(pair[1], &d, 1) != 1 || c != d) bad[6]++; }
    if (m[99] != (char)id) bad[7]++;
    free(m);
    errno = id + 1;
    if (i % 16 == 0) sched_yield();
    if (errno != id + 1) bad[8]++;
  }
  for (unsigned i = 0; i < sizeof mine; ++i) if (mine[i] != (char)(id + 1)) { bad[9]++; break; }
  char want[64];
  sprintf(want, "thread %d", id);
  if (strcmp(pthread_getspecific(key), want)) bad[10]++;
  if (my_signals != 25) bad[11]++;
  if (pair[0] >= 0) { close(pair[0]); close(pair[1]); }
  sigaltstack(&off, NULL);
  free(ss.ss_sp);
  return (void*)(long)(id * 3);
}

int main(void) {
  pthread_t t[N];
  pthread_attr_t a;
  size_t size = 0;
  struct sigaction sa = {.sa_handler = on_usr, .sa_flags = SA_ONSTACK | SA_NODEFER};
  CHECK("sigaction", !sigaction(SIGUSR1, &sa, NULL));
  pthread_key_create(&key, key_gone);
  for (int i = 0; i < 4; ++i) pthread_mutex_init(&lock[i], NULL);
  pthread_attr_init(&a);
  CHECK("default stack size", !pthread_attr_getstacksize(&a, &size) && size == 8 << 20);
  CHECK("1 MB stacks", !pthread_attr_setstacksize(&a, 1 << 20) && !pthread_attr_getstacksize(&a, &size) && size == 1 << 20);
  for (int round = 0; round < 3; ++round) {
    long sum = 0, total = 0;
    int same = 0, failed = 0;
    ready = start_now = destroyed = signals_seen = 0;
    memset(shared, 0, sizeof shared);
    for (long i = 0; i < N; ++i) if (pthread_create(&t[i], &a, work, (void*)i)) { failed = 1; break; }
    CHECK("40 threads start", !failed);
    if (failed) return CHECK_END();
    pthread_mutex_lock(&all);
    while (ready < N) pthread_cond_wait(&changed, &all);
    start_now = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&all);
    for (int i = 0; i < N; ++i) { void* r; pthread_join(t[i], &r); sum += (long)r; }
    for (int i = 0; i < 4; ++i) total += shared[i];
    for (int i = 0; i < N; ++i) for (int k = 0; k < i; ++k) same += tids[i] == tids[k] || tids[i] == getpid();
    CHECK("results", sum == 3 * N * (N - 1) / 2);
    CHECK("no increment lost", total == N * 1500);
    CHECK("thread ids differ", !same);
    CHECK("thread data destroyed", destroyed == N);
    CHECK("1000 signals", signals_seen == N * 25);
  }
  static const char* const what[] = {"signal handlers ran on their own stacks", "sigaltstack", "deep stacks", "socketpair", "rwlock", "clock never goes back",
    "bytes through sockets", "memory", "errno is per thread", "thread variables", "thread data", "each thread got its own signals"};
  for (int i = 0; i < 12; ++i) CHECK(what[i], !bad[i]);
  int gone = 0;
  pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  for (int i = 0; i < 200; ++i) if (pthread_create(&t[0], &a, (void* (*)(void*))usleep, (void*)100l)) ++gone;
  CHECK("200 detached threads", !gone);
  usleep(100000);
  return CHECK_END();
}
