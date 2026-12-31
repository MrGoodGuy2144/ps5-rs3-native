// SPDX-License-Identifier: GPL-3.0-or-later
/* The program's heap: mimalloc (third_party/mimalloc) on direct memory. Freed
 * memory stays with the heap and is handed out again without touching the system,
 * which matters because the game allocates thousands of 2 MB blocks while loading.
 * mimalloc's two per-thread pointers live in struct guest_thread. */
#include "core_internal.h"

#define NDEBUG 1
#define MI_DEBUG 0
#define MI_SECURE 0
#define MI_PROFILE 0
#define MI_GUARDED 0
#define MI_STATS 1
#define MI_TLS_MODEL_FIXED 1
#define MI_TLS_MODEL_FIXED_DEFAULT (offsetof(struct guest_thread, heap_private) / 8)
#define MI_TLS_MODEL_FIXED_CACHED (offsetof(struct guest_thread, heap_private) / 8 + 1)
#define MI_PRIM_THREAD_POINTER() ((void**)SELF())
#define MI_DEFAULT_ARENA_RESERVE (1024L * 1024L) /* KiB; a quarter of it, 256 MB, is taken at a time */
#define MI_DEFAULT_ARENA_EAGER_COMMIT 1
#define MI_DEFAULT_REMAP_THRESHOLD 0
#define MI_DEFAULT_ALLOW_THP 0
#define MI_PRIM_CUSTOM "../../../../src/ps5/core_heap_os.h"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include <unistd.h>
#define pathconf(path, what) 1024L /* mimalloc's unused realpath; the real one would need libkernel_sys */
#include "../../third_party/mimalloc/src/static.c"
#include "mimalloc-stats.h"

static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static void open_heap(void) {
  mi_option_set(mi_option_purge_delay, -1); /* never give freed memory back */
  mi_option_set(mi_option_os_extend, 0);
  mi_process_init();
}
static inline void ready(void) {
  ENTER();
  if (__builtin_expect(!SELF()->heap_private[0], 0)) pthread_once(&g_once, open_heap);
}
static void* result(void* p, size_t n) {
  if (__builtin_expect(!p, 0)) {
    CORE_LOG_ONCE("the program's heap has no memory for %zu bytes", n);
    SELF()->guest_errno = LINUX_ENOMEM;
  }
  return p;
}

void* ps5_malloc(size_t n) { ready(); return result(mi_malloc(n), n); }
void* ps5_calloc(size_t n, size_t size) { ready(); return result(mi_calloc(n, size), n * size); }
void* ps5_realloc(void* p, size_t n) {
  ready();
  if (p && !n) { mi_free(p); return NULL; } /* as glibc does */
  return result(mi_realloc(p, n), n);
}
void ps5_free(void* p) { if (p) { ready(); mi_free(p); } }
void* ps5_memalign(size_t align, size_t n) {
  ready();
  size_t a = 16;
  while (a < align && a < ((size_t)1 << 40)) a *= 2; /* glibc rounds odd alignments up */
  return result(mi_malloc_aligned(n, a), n);
}
int core_heap_owns(const void* p) { return p && mi_is_in_heap_region(p); }
size_t ps5_malloc_usable_size(void* p) { return p ? mi_usable_size(p) : 0; }

struct linux_mallinfo { int arena, ordblks, smblks, hblks, hblkhd, usmblks, fsmblks, uordblks, fordblks, keepcost; };
struct linux_mallinfo ps5_mallinfo(void) {
  struct linux_mallinfo m = {0};
  static mi_stats_t s;
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  ready();
  pthread_mutex_lock(&lock);
  s.size = sizeof s;
  s.version = MI_STAT_VERSION;
  mi_stats_get(&s);
  int64_t all = s.reserved.current, used = s.page_committed.current;
  pthread_mutex_unlock(&lock);
  if (used > all) all = used;
  /* The fields are 32-bit on Linux as well and wrap around the same way there. */
  m.arena = (int)(uint32_t)all;
  m.uordblks = (int)(uint32_t)used;
  m.fordblks = (int)(uint32_t)(all - used);
  return m;
}

void core_heap_thread_done(void) { if (SELF()->heap_private[0]) mi_thread_done(); }
