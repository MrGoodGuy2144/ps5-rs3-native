// SPDX-License-Identifier: GPL-3.0-or-later
/* The program's heap on the PC, with "direct memory" that is full of old contents.
 * sources: src/ps5/core_heap.c src/ps5/core_random.c -Ithird_party/mimalloc/include */
#define _GNU_SOURCE
#include <malloc.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include "core_internal.h"

_Thread_local struct guest_thread test_guest_thread;
static int maps, unmaps, bad;
void core_log(const char* f, ...) { if (getenv("SHOW")) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); } }
_Noreturn void core_die(const char* f, ...) { puts(f); exit(1); }
void* core_direct_map(size_t n, size_t align, const char* what) {
  (void)what;
  __atomic_add_fetch(&maps, 1, __ATOMIC_RELAXED);
  if (align < 65536) align = 65536;
  char* p = mmap(NULL, n + align, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (p == MAP_FAILED) return NULL;
  p = (char*)(((uintptr_t)p + align - 1) & ~(align - 1));
  /* Old contents: all of small blocks, a word per page of big ones. */
  if (n <= 8u << 20) memset(p, 0xdb, n); else for (size_t i = 0; i < n; i += 4096) memset(p + i, 0xdb, 64);
  return p;
}
int core_direct_unmap(void* p, size_t n) { __atomic_add_fetch(&unmaps, 1, __ATOMIC_RELAXED); return munmap(p, n); }
#define CHECK(c) do { if (!(c)) { printf("FAIL ps5 heap line %d: %s\n", __LINE__, #c); __atomic_store_n(&bad, 1, __ATOMIC_RELAXED); } } while (0)

enum { THREADS = 48, ROUNDS = 8, SHARED = 512 };
static void* shared[SHARED]; /* blocks that another thread frees */
static unsigned next(unsigned* s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return *s; }
static void check_free(uint32_t* p) {
  if (!p) return;
  uint32_t n = p[0], tag = p[1];
  if (tag != (n ^ 0x5a5a5a5au)) { CHECK(!"block header intact"); return; }
  if (((uint8_t*)p)[n - 1] != (uint8_t)n) CHECK(!"block end intact");
  ps5_free(p);
}
static void* worker(void* arg) {
  unsigned s = (unsigned)(size_t)arg * 2654435761u + 1;
  for (int i = 0; i < 6000; ++i) {
    unsigned r = next(&s), n = r % 100 < 90 ? 16 + r % 2000 : r % 100 < 99 ? 4096 + r % 60000 : 100000 + r % 500000;
    uint32_t* p;
    if (r & 0x10000) {
      p = ps5_calloc(1, n);
      for (unsigned k = 0; p && k < n; k += 61) if (((uint8_t*)p)[k]) { CHECK(!"calloc is zero"); break; }
    } else if (r & 0x20000) { p = ps5_memalign(256, n); CHECK(((uintptr_t)p & 255) == 0); }
    else p = ps5_malloc(n);
    if (!p) { CHECK(!"memory"); break; }
    CHECK(((uintptr_t)p & 15) == 0);
    p[0] = n; p[1] = n ^ 0x5a5a5a5au; ((uint8_t*)p)[n - 1] = (uint8_t)n;
    check_free(__atomic_exchange_n(&shared[next(&s) % SHARED], p, __ATOMIC_ACQ_REL));
  }
  core_heap_thread_done(); /* as guest_thread_leave() does */
  return NULL;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static void* first(void* p) { *(char**)p = ps5_malloc(100); strcpy(*(char**)p, "first"); core_heap_thread_done(); return NULL; }

int main(void) {
  /* The thread that opens the heap may be a short one. */
  char* f = NULL;
  pthread_t ft;
  pthread_create(&ft, NULL, first, &f);
  pthread_join(ft, NULL);
  CHECK(f && !strcmp(f, "first")); ps5_free(f);
  void* z = ps5_malloc(0);
  void* foreign = malloc(100);
  CHECK(core_heap_owns(z) && !core_heap_owns(foreign) && !core_heap_owns(NULL) && !core_heap_owns(&z)); free(foreign);
  CHECK(z); ps5_free(z); ps5_free(NULL);
  char* g = ps5_realloc(NULL, 10);
  strcpy(g, "123456789");
  for (size_t n = 100; n < 40u << 20; n = n * 5 / 2) { g = ps5_realloc(g, n); CHECK(g && !strcmp(g, "123456789")); CHECK(ps5_malloc_usable_size(g) >= n); g[n - 1] = 1; }
  CHECK(ps5_realloc(g, 0) == NULL);
  for (size_t a = 1; a <= 1u << 21; a *= 2) { char* p = ps5_memalign(a, a + 3); CHECK(p && !((uintptr_t)p & (a - 1))); memset(p, 1, a + 3); ps5_free(p); }
  CHECK(((uintptr_t)ps5_memalign(24, 100) & 31) == 0);
  test_guest_thread.guest_errno = 0;
  CHECK(!ps5_malloc((size_t)1 << 62) && test_guest_thread.guest_errno == LINUX_ENOMEM);
  CHECK(!ps5_calloc((size_t)1 << 40, (size_t)1 << 40));

  /* The game's loading pattern: thousands of 2 MB blocks, a few hundred alive. */
  enum { ALIVE = 100 };
  static char* live[ALIVE];
  for (int i = 0; i < ALIVE; ++i) { live[i] = ps5_malloc((2u << 20) + 4096); live[i][0] = 1; }
  int before = maps;
  double t = now();
  for (int i = 0; i < 70000; ++i) { int k = i * 37 % ALIVE; ps5_free(live[k]); live[k] = ps5_malloc((2u << 20) + (unsigned)(i % 5) * 4096); live[k][0] = 1; }
  t = now() - t;
  CHECK(maps == before); /* no new memory from the system */
  for (int i = 0; i < ALIVE; ++i) ps5_free(live[i]);

  double t2 = now();
  int after_half = 0;
  for (int r = 0; r < ROUNDS; ++r) { /* threads come and go, their blocks stay valid */
    pthread_t th[THREADS];
    for (size_t i = 0; i < THREADS; ++i) pthread_create(&th[i], NULL, worker, (void*)(i + 1 + (size_t)r * 100));
    for (int i = 0; i < THREADS; ++i) pthread_join(th[i], NULL);
    if (r < ROUNDS / 2) after_half = maps; /* the most threads at once varies a little at first */
  }
  t2 = now() - t2;
  CHECK(maps <= after_half + 1);
  for (int i = 0; i < SHARED; ++i) check_free(shared[i]);
  if (!bad) printf("ok   ps5 heap (%d threads; 2 MB block %.2f us; %d blocks from the system, %d given back; mix %.0f ns)\n",
                   THREADS, t / 70000 * 1e6, maps, unmaps, t2 * 1e9 / (THREADS * ROUNDS * 6000.0));
  return bad;
}
