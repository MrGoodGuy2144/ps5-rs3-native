// SPDX-License-Identifier: GPL-3.0-or-later
/* mimalloc's operating system layer: memory comes from core_direct_map() in big
 * chunks that stay for good. Included by third_party/mimalloc/src/prim/prim.c. */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

void _mi_prim_mem_init(mi_os_mem_config_t* c) {
  c->page_size = 0x4000;
  c->large_page_size = 0;
  c->alloc_granularity = 0x10000;
  c->virtual_address_bits = 47;
  c->has_overcommit = false;       /* direct memory is real memory from the start */
  c->has_partial_free = false;
  c->has_virtual_reserve = false;
  c->has_reset = false;
  c->has_aligned_alloc = true;
  c->has_remap = false;
}
int _mi_prim_alloc(void* hint, size_t size, size_t align, bool commit, bool allow_large, bool* is_large, bool* is_zero, void** addr) {
  (void)hint; (void)allow_large;
  *is_large = false;
  *is_zero = false; /* old contents: calloc clears what it hands out */
  *addr = core_direct_map(size, align, size >= ((size_t)32 << 20) ? "the program's heap" : "heap tables");
  if (!*addr) return ENOMEM;
  if (!commit) { /* mimalloc counts on zeros in what it only reserves (its page map, 2 MB) */
    memset(*addr, 0, size);
    *is_zero = true;
  }
  return 0;
}
int _mi_prim_free(void* addr, size_t size) { return core_direct_unmap(addr, size) ? EINVAL : 0; }
int _mi_prim_commit(void* a, size_t n, bool* is_zero) { (void)a; (void)n; *is_zero = false; return 0; }
int _mi_prim_decommit(void* a, size_t n, bool* needs_recommit, bool* is_zero) { (void)a; (void)n; *needs_recommit = false; *is_zero = false; return 0; }
int _mi_prim_reset(void* a, size_t n, bool eager) { (void)a; (void)n; (void)eager; return 0; }
int _mi_prim_guard(void* a, size_t n, bool set, bool committed) { (void)a; (void)n; (void)set; (void)committed; return 0; }
int _mi_prim_guard_mark(void* a, size_t n, bool set) { (void)a; (void)n; (void)set; return ENOTSUP; }
int _mi_prim_guard_mark_verify(void* a, size_t n) { (void)a; (void)n; return ENOTSUP; }
int _mi_prim_protect(void* a, size_t n, mi_protect_t p) { (void)a; (void)n; (void)p; return 0; }
int _mi_prim_remap_move(void* s, void* d, size_t n) { (void)s; (void)d; (void)n; return ENOTSUP; }
int _mi_prim_alloc_huge_os_pages(void* h, size_t n, int node, bool* z, void** addr) { (void)h; (void)n; (void)node; *z = false; *addr = NULL; return ENOMEM; }
size_t _mi_prim_numa_node(void) { return 0; }
size_t _mi_prim_numa_node_count(void) { return 1; }
mi_msecs_t _mi_prim_clock_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (mi_msecs_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
void _mi_prim_process_info(mi_process_info_t* p) { (void)p; }
void _mi_prim_out_stderr(const char* msg) { core_log("heap: %s", msg); }
int _mi_prim_getenv(const char* name, char* result, size_t size) { (void)name; (void)result; (void)size; return 0; }
bool _mi_prim_env_visit(mi_env_visit_fun* visit, void* arg) { (void)visit; (void)arg; return true; } /* no settings from outside */
bool _mi_prim_random_buf(void* buf, size_t n) { arc4random_buf(buf, n); return true; }
/* guest_thread_leave() calls core_heap_thread_done(), so no thread hooks are needed. */
void _mi_prim_thread_init_auto_done(void) {}
void _mi_prim_thread_done_auto_done(void) {}
void _mi_prim_thread_associate_default_theap(mi_ptr_signed(mi_theap_t) t) { (void)t; }
void _mi_prim_thread_init(void) {}
bool _mi_prim_thread_is_in_threadpool(void) { return false; }
void _mi_prim_thread_yield(void) { sched_yield(); }
bool _mi_prim_process_is_killed(void) { return false; }
#define MI_PRIM_HAS_PROCESS_ATTACH 1 /* starts with the first allocation of the program, never before */
