/* TLS block of the client's size, checked in many threads incl. reused stacks. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
static _Thread_local unsigned char big[0xfca0 - 32] __attribute__((aligned(16)));
static _Thread_local long a; static _Thread_local void* self;
static pthread_barrier_t bar;
static void* th(void* p) {
  long id = (long)p; if (a || self) return (void*)1;
  for (size_t i = 0; i < sizeof big; i++) if (big[i]) return (void*)2;
  memset(big, (int)id + 1, sizeof big); a = id; self = &a;
  pthread_barrier_wait(&bar);
  for (size_t i = 0; i < sizeof big; i++) if (big[i] != (unsigned char)(id + 1)) return (void*)3;
  return a == id && self == &a ? 0 : (void*)4;
}
int main(void) {
  long bad = 0; pthread_barrier_init(&bar, 0, 32);
  for (int r = 0; r < 6; r++) { pthread_t t[32];
    for (long i = 0; i < 32; i++) pthread_create(&t[i], 0, th, (void*)(i + r));
    for (int i = 0; i < 32; i++) { void* v; pthread_join(t[i], &v); bad += (long)v; } }
  printf("bad=%ld main=%ld\n", bad, a); return bad != 0;
}
