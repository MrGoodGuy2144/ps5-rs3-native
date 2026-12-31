#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <errno.h>
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t c = PTHREAD_COND_INITIALIZER;
static pthread_once_t o = PTHREAD_ONCE_INIT; static pthread_key_t k; static int once, turn, sum, dt;
static void init(void) { once++; } static void kd(void* p) { __sync_fetch_and_add(&dt, 1); }
static void* th(void* p) { int id = (long)p; pthread_once(&o, init); pthread_setspecific(k, p);
  for (int r = 0; r < 50; r++) { pthread_mutex_lock(&m); while (turn % 4 != id) pthread_cond_wait(&c, &m); turn++; sum += id; pthread_cond_broadcast(&c); pthread_mutex_unlock(&m); }
  return pthread_getspecific(k); }
int main(void) { pthread_t t[4]; pthread_key_create(&k, kd); pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 1 << 20);
  for (long i = 0; i < 4; i++) pthread_create(&t[i], &a, th, (void*)i);
  long s = 0; for (int i = 0; i < 4; i++) { void* v; pthread_join(t[i], &v); s += (long)v; }
  struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 20000000; if (ts.tv_nsec >= 1000000000) ts.tv_nsec -= 1000000000, ts.tv_sec++;
  pthread_mutex_lock(&m); int r = pthread_cond_timedwait(&c, &m, &ts); pthread_mutex_unlock(&m);
  printf("once=%d turn=%d sum=%d ret=%ld keydtor=%d timedout=%d\n", once, turn, sum, s, dt, r == ETIMEDOUT); return 0; }
