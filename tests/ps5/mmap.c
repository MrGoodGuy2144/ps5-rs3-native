// SPDX-License-Identifier: GPL-3.0-or-later
/* The program's mmap family and _setjmp on the PC.
 * sources: src/ps5/core_mmap.c src/ps5/core_setjmp.S src/ps5/linux_errno.c */
#define _GNU_SOURCE
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "core_internal.h"
#include "linux_core.h"

_Thread_local struct guest_thread test_guest_thread;
static int bad, live;
void core_log(const char* f, ...) { (void)f; }
int core_protect(void* p, size_t n, int prot) { return mprotect(p, n, prot); }
void* ps5_calloc(size_t n, size_t s) { __atomic_add_fetch(&live, 1, __ATOMIC_RELAXED); return calloc(n, s); }
void* ps5_memalign(size_t a, size_t n) {
  __atomic_add_fetch(&live, 1, __ATOMIC_RELAXED);
  void* p = aligned_alloc(a, n);
  if (p) memset(p, 0xdb, n); /* also fails if memory came back read-only */
  return p;
}
void ps5_free(void* p) { if (p) __atomic_sub_fetch(&live, 1, __ATOMIC_RELAXED); free(p); }
void* ps5_mmap64(void*, size_t, int, int, int, int64_t);
int ps5_munmap(void*, size_t);
void* ps5_mremap(void*, size_t, size_t, int, ...);
int ps5_mprotect(void*, size_t, int);
int ps5_madvise(void*, size_t, int);
int ps5_mlock(const void*, size_t);
int ps5__setjmp(void*) __attribute__((returns_twice));
void ps5__longjmp(void*, int) __attribute__((noreturn));
#define CHECK(c) do { if (!(c)) { printf("FAIL ps5 mmap line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
#define ANON (MAP_PRIVATE | MAP_ANONYMOUS)
#define PG 16384
static int zero(const char* p, size_t n) { for (size_t i = 0; i < n; ++i) if (p[i]) return 0; return 1; }

static void* many(void* arg) {
  char* p[64] = {0};
  unsigned s = (unsigned)(size_t)arg;
  for (int i = 0; i < 4000; ++i) {
    s = s * 1103515245 + 12345;
    int k = s >> 16 & 63;
    size_t n = k < 60 ? 65536 : 3u << 20;
    if (p[k]) { if (p[k][n - 1] != (char)k) bad = 1; ps5_munmap(p[k], n); p[k] = NULL; }
    else { p[k] = ps5_mmap64(NULL, n, 3, ANON, -1, 0); if (p[k] == MAP_FAILED || p[k][0] || p[k][n - 1]) bad = 1; else p[k][n - 1] = (char)k; }
  }
  for (int k = 0; k < 64; ++k) if (p[k]) ps5_munmap(p[k], k < 60 ? 65536 : 3u << 20);
  return NULL;
}
static uint64_t jb[25]; /* the size of Linux's jmp_buf, 200 bytes */
static __attribute__((noinline)) void deep(int n) { volatile char pad[100]; pad[0] = 1; if (n) deep(n - 1); else ps5__longjmp(jb, pad[0] - 1); }

int main(void) {
  char* p = ps5_mmap64(NULL, 5 * PG, 3, ANON, -1, 0);
  CHECK(p != MAP_FAILED && !((uintptr_t)p & (PG - 1)) && zero(p, 5 * PG));
  memset(p, 1, 5 * PG);
  CHECK(!ps5_munmap(p + PG, PG) && live == 2);           /* a hole in the middle */
  CHECK(!ps5_munmap(p + PG, PG) && p[0] == 1);           /* twice is fine on Linux */
  CHECK(ps5_mmap64(p + PG, PG, 3, ANON | MAP_FIXED, -1, 0) == MAP_FAILED);
  CHECK(!ps5_madvise(p + 2 * PG, PG, MADV_DONTNEED) && zero(p + 2 * PG, PG) && p[3 * PG] == 1);
  CHECK(!ps5_mlock(p, 100) && ps5_mlock(&bad, 4) == -1);
  CHECK(!ps5_munmap(p, 5 * PG) && live == 0);            /* the rest, over the hole */

  p = ps5_mmap64(NULL, 4 * PG, 0, ANON, -1, 0);          /* reserve, then open parts */
  CHECK(p != MAP_FAILED && !ps5_mprotect(p + PG, PG, 3));
  p[PG] = 5;
  CHECK(ps5_mmap64(p + 2 * PG, PG, 3, ANON | MAP_FIXED, -1, 0) == p + 2 * PG && zero(p + 2 * PG, PG));
  CHECK(!ps5_munmap(p, 4 * PG) && live == 0);
  CHECK(ps5_mprotect(p + 1, PG, 3) == -1 && test_guest_thread.guest_errno == LINUX_EINVAL);

  p = ps5_mmap64(NULL, 2 * PG, 3, ANON, -1, 0);
  p[0] = 7; p[2 * PG - 1] = 8;
  p = ps5_mremap(p, 2 * PG, 10 * PG, MREMAP_MAYMOVE);
  CHECK(p != MAP_FAILED && p[0] == 7 && p[2 * PG - 1] == 8 && zero(p + 2 * PG, 8 * PG));
  CHECK(ps5_mremap(p, 10 * PG, PG, 0) == p && p[0] == 7);
  CHECK(!ps5_munmap(p, PG) && live == 0);

  FILE* f = tmpfile();
  for (int i = 0; i < 5000; ++i) fwrite(&i, 4, 1, f);
  fflush(f);
  int* q = ps5_mmap64(NULL, 20000, PROT_READ, MAP_PRIVATE, fileno(f), 0);
  CHECK(q != MAP_FAILED && q[0] == 0 && q[4999] == 4999 && q[5000] == 0);
  CHECK(!ps5_munmap(q, 20000));
  CHECK(ps5_mmap64(NULL, 4096, 3, MAP_SHARED, fileno(f), 0) == MAP_FAILED && test_guest_thread.guest_errno == LINUX_ENODEV);
  CHECK(ps5_mmap64(NULL, 4096, 3, MAP_PRIVATE, 9999, 0) == MAP_FAILED && test_guest_thread.guest_errno == LINUX_EBADF);
  CHECK(ps5_mmap64(NULL, 0, 3, ANON, -1, 0) == MAP_FAILED && live == 0);

  pthread_t t[16];
  for (size_t i = 0; i < 16; ++i) pthread_create(&t[i], NULL, many, (void*)(i + 1));
  for (int i = 0; i < 16; ++i) pthread_join(t[i], NULL);
  CHECK(live == 0);

  volatile int round = 0;
  int r = ps5__setjmp(jb);
  CHECK(r == (round ? 1 : 0)); /* longjmp with 0 arrives as 1 */
  if (!round++) deep(20);
  CHECK(round == 2);
  if (!bad) puts("ok   ps5 mmap (parts, protection, files, 16 threads; setjmp)");
  return bad;
}
