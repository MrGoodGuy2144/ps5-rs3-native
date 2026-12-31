/* Loader only: proves that &thread_local really goes through the slot at
 * %fs:-0xfca8 and not through %fs:0, by shifting the slot for a moment. */
#include <pthread.h>
#include <stdio.h>
static _Thread_local int x;
__attribute__((noipa)) int* addr(void) { return &x; }
static long rd(void) { long v; __asm__("mov %%fs:(%1), %0" : "=r"(v) : "r"(-0xfca8L)); return v; }
static void wr(long v) { __asm__("mov %0, %%fs:(%1)" : : "r"(v), "r"(-0xfca8L) : "memory"); }
static void* th(void* p) { long old = rd(); char* one = (char*)addr(); wr(old + 0x1000); char* two = (char*)addr(); wr(old); return (void*)(long)(two - one == 0x1000 && (char*)addr() == one); }
int main(void) { long n = (long)th(0); for (int i = 0; i < 20; i++) { pthread_t t; void* v; pthread_create(&t, 0, th, 0); pthread_join(t, &v); n += (long)v; } printf("slot used in %ld of 21 threads\n", n); return n != 21; }
