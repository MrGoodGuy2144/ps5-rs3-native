// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "loader.h"
typedef struct {
  void* target;            /* NULL: no implementation, stop at the first call */
  const char* name;
  const char* from;        /* library the import belongs to */
  int kind;
  uint32_t order;          /* 1 = first import ever called */
  uint64_t first_tsc;
  void* first_caller;
  uint16_t first_thread;
} slot;
typedef struct { uint64_t tp; uint32_t id; } thread_key;
extern slot g_slots[MAX_SLOTS];
extern uint32_t g_nslots;
extern uint32_t g_counts[MAX_THREADS][MAX_SLOTS]; /* each row is written by one thread only */
extern uint32_t g_nthreads, g_order;
uint8_t* slot_hook_address(void);
extern struct thread_info { void* start; void* object; uint64_t tsc; int tid; } g_threads[MAX_THREADS];
uint32_t trace_thread_id(void);
void slot_missing(const slot* s, void* caller);
static inline uint64_t rdtsc(void) { uint32_t a, d; __asm__("rdtsc" : "=a"(a), "=d"(d)); return (uint64_t)d << 32 | a; }
