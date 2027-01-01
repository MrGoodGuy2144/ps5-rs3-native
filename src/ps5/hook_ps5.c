// SPDX-License-Identifier: GPL-3.0-or-later
/* Runs on every import call (see stubs.S). The caller's xmm registers are live, so
 * no vector instructions here. Notes the call in the thread's ring. */
#include "core_internal.h"
#include "loader.h"
#include "trace.h"

slot g_slots[MAX_SLOTS];
uint32_t g_nslots;
int g_trace; /* PC only */
extern char ldr_stubs[];

__attribute__((noinline)) static void* missing(const slot* s, void* caller) {
  const image* im = image_from_addr(caller);
  core_die("import without an implementation was called: %s (area %s), from %s+%#lx", s->name, s->from,
           im ? im->name : "?", im ? (unsigned long)((uint8_t*)caller - im->base) : 0ul);
}

/* The caller's floating point arguments are live: kept around the call. */
__attribute__((noinline)) static void note(const slot* s, void* caller) {
  const image* im = image_from_addr(caller);
  core_calls_note(s->name, im ? im->name : "?", im ? (unsigned long)((uint8_t*)caller - im->base) : 0ul);
}
__attribute__((noinline, target("general-regs-only"))) static void note_keeping_registers(const slot* s, void* caller) {
  uint8_t room[512 + 16], *at = (uint8_t*)(((uintptr_t)room + 15) & ~(uintptr_t)15);
  __asm__ volatile("fxsaveq (%0)" : : "r"(at) : "memory");
  note(s, caller);
  __asm__ volatile("fxrstorq (%0)" : : "r"(at) : "memory");
}

__attribute__((target("general-regs-only"))) void* slot_hook(uint32_t i, void* caller) {
  const slot* s = &g_slots[i];
  uint64_t magic; /* written out here: inline functions built for vectors would become calls */
  __asm__ volatile("movq %%fs:0x30, %0" : "=r"(magic));
  if (magic == GUEST_MAGIC) {
    struct guest_thread* t;
    __asm__ volatile("movq %%fs:0, %0" : "=r"(t));
    uint32_t at = t->ring_at++ & (CALL_RING - 1);
    t->ring[at].import = i;
    t->ring[at].caller = caller;
  }
  if (__builtin_expect(g_note_calls, 0)) note_keeping_registers(s, caller);
  if (__builtin_expect(!s->target, 0)) return missing(s, caller);
  return s->target;
}

void* slot_new(const char* name, const char* from, void* target, int kind) {
  uint32_t i = __atomic_fetch_add(&g_nslots, 1, __ATOMIC_RELAXED);
  if (i >= MAX_SLOTS) core_die("more than %d import stubs", MAX_SLOTS);
  g_slots[i].name = name;
  g_slots[i].from = from;
  g_slots[i].kind = kind;
  g_slots[i].target = target;
  return ldr_stubs + 16 * (size_t)i;
}
uint8_t* slot_hook_address(void) { return (uint8_t*)slot_hook; }
