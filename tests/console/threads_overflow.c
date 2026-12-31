// SPDX-License-Identifier: GPL-3.0-or-later
/* A thread that uses up its stack: the crash report must work all the same. */
#include <pthread.h>
__attribute__((noinline)) static int deeper(volatile char* p) { volatile char b[4096]; b[0] = p ? p[0] : 1; return deeper(b) + b[0]; }
static void* run(void* p) { return (void*)(long)deeper(p); }
int main(void) { pthread_t t; if (!pthread_create(&t, 0, run, 0)) pthread_join(t, 0); return 0; }
