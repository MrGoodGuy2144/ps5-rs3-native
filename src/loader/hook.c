// SPDX-License-Identifier: GPL-3.0-or-later
/* Runs on every import call. Built with -mgeneral-regs-only: the caller's
 * floating-point arguments are still live in xmm registers. No library calls on
 * the normal path. */
#include "trace.h"

slot g_slots[MAX_SLOTS];
uint32_t g_nslots, g_nthreads, g_order;
uint32_t g_counts[MAX_THREADS][MAX_SLOTS];
struct thread_info g_threads[MAX_THREADS];
static thread_key g_keys[4096]; /* thread pointer -> thread number, open addressing */

/* `fresh`: a thread has just started; a reused stack must not keep the old number. */
static uint32_t lookup(int fresh) {
  uint64_t tp;
  __asm__("mov %%fs:0, %0" : "=r"(tp));
  for (uint32_t h = (uint32_t)((tp * 0x9E3779B97F4A7C15ull) >> 52), n = 0; n < 4096; ++n, h = (h + 1) & 4095) {
    uint64_t k = __atomic_load_n(&g_keys[h].tp, __ATOMIC_ACQUIRE);
    if (k == tp && !fresh) return g_keys[h].id;
    if (!k) {
      uint64_t zero = 0;
      if (!__atomic_compare_exchange_n(&g_keys[h].tp, &zero, tp, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) { --n; h = (h - 1) & 4095; continue; }
      k = tp;
    }
    if (k == tp) {
      uint32_t id = __atomic_fetch_add(&g_nthreads, 1, __ATOMIC_RELAXED);
      if (id >= MAX_THREADS) id = MAX_THREADS - 1; /* the rest share the last row */
      g_threads[id].tsc = rdtsc();
      return g_keys[h].id = id;
    }
  }
  return MAX_THREADS - 1;
}
uint32_t trace_thread_id(void) { return lookup(0); }
uint32_t trace_thread_fresh(void) { return lookup(1); }

void* slot_hook(uint32_t i, void* caller) {
  slot* s = &g_slots[i];
  if (g_trace) {
    uint32_t t = lookup(0);
    if (++g_counts[t][i] == 1 && !__atomic_load_n(&s->first_caller, __ATOMIC_RELAXED)) {
      void* none = 0;
      if (__atomic_compare_exchange_n(&s->first_caller, &none, caller, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
        s->first_thread = (uint16_t)t;
        s->first_tsc = rdtsc();
        s->order = __atomic_add_fetch(&g_order, 1, __ATOMIC_RELAXED);
      }
    }
  }
  if (!s->target) slot_missing(s, caller);
  return s->target;
}
