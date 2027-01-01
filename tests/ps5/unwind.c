// SPDX-License-Identifier: GPL-3.0-or-later
/* GCC's real unwinder on the answers of core_dl.c: it must find a description for every
 * address, because without one it reads the code there, which ends the app on the PS5.
 * sources: src/ps5/core_dl.c -lgcc_s */
#define _GNU_SOURCE
#include <link.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unwind.h>
#include "core_internal.h"
#include "linux_core.h"
#include "loader.h"

_Thread_local struct guest_thread test_guest_thread;
image g_images[MAX_IMAGES];
int g_nimages;
void core_log(const char* f, ...) { (void)f; }
_Noreturn void core_die(const char* f, ...) { puts(f); exit(1); }
void* core_import(const char* n) { (void)n; return NULL; }
void* image_export(const char* n, const image* not, const image** o, int* t) { (void)n; (void)not; (void)o; (void)t; return NULL; }
const Elf64_Sym* image_nearest(const image* im, const void* a) { (void)im; (void)a; return NULL; }
image* image_from_addr(const void* a) {
  for (int i = 0; i < g_nimages; ++i) if ((uint8_t*)a >= g_images[i].base && (uint8_t*)a < g_images[i].base + g_images[i].span) return &g_images[i];
  return NULL;
}
int ps5__dl_find_object(void*, struct linux_dl_find_object*);
int ps5_dl_iterate_phdr(int (*)(struct linux_dl_phdr_info*, size_t, void*), void*);
static int asked;
int _dl_find_object(void* pc, struct dl_find_object* out) { /* libgcc_s uses this one */
  struct linux_dl_find_object x;
  ++asked;
  int r = ps5__dl_find_object(pc, &x);
  memset(out, 0, sizeof *out);
  out->dlfo_map_start = x.map_start;
  out->dlfo_map_end = x.map_end;
  out->dlfo_eh_frame = x.eh_frame;
  return r;
}
struct dwarf_eh_bases { void *tbase, *dbase, *func; };
extern const void* _Unwind_Find_FDE(void*, struct dwarf_eh_bases*);

#define CHECK(c) do { if (!(c)) { printf("FAIL ps5 unwind line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
static int bad, frames, outside_frames;
static _Unwind_Reason_Code step(struct _Unwind_Context* c, void* p) {
  (void)p;
  if (!_Unwind_GetIP(c)) return _URC_NO_REASON; /* the end, also visited on Linux */
  ++frames;
  if (!image_from_addr((void*)_Unwind_GetIP(c))) ++outside_frames;
  return _URC_NO_REASON;
}
static int first_object(struct dl_phdr_info* i, size_t n, void* p) { /* the test itself is the "program" */
  (void)n; (void)p;
  uint64_t end = 0;
  for (int k = 0; k < i->dlpi_phnum; ++k) if (i->dlpi_phdr[k].p_type == PT_LOAD) end = i->dlpi_phdr[k].p_vaddr + i->dlpi_phdr[k].p_memsz;
  g_images[0].base = (uint8_t*)i->dlpi_addr;
  g_images[0].span = end;
  g_images[0].phdr = i->dlpi_phdr;
  g_images[0].phnum = i->dlpi_phnum;
  g_nimages = 1;
  return 1;
}
struct query { uint64_t pc; int found; const uint8_t* header; };
static int look(struct linux_dl_phdr_info* i, size_t n, void* p) {
  struct query* q = p;
  (void)n;
  const Elf64_Phdr* h = i->dlpi_phdr;
  const uint8_t* header = NULL;
  int in = 0;
  for (int k = 0; k < i->dlpi_phnum; ++k) {
    uint64_t a = i->dlpi_addr + h[k].p_vaddr;
    if (h[k].p_type == PT_LOAD && q->pc >= a && q->pc < a + h[k].p_memsz) in = 1;
    if (h[k].p_type == PT_GNU_EH_FRAME) header = (const uint8_t*)a;
  }
  if (in) { ++q->found; q->header = header; }
  return 0;
}
static struct query ask(uint64_t pc) { struct query q = {pc, 0, NULL}; ps5_dl_iterate_phdr(look, &q); return q; }

int main(void) {
  struct dwarf_eh_bases b;
  dl_iterate_phdr(first_object, NULL);
  uint64_t low = (uint64_t)g_images[0].base, high = low + g_images[0].span;
  const void* outside = _Unwind_Find_FDE((void*)0x400010, &b);
  CHECK(outside && asked);
  CHECK(_Unwind_Find_FDE((void*)0x7fff12345678, &b) == outside);
  const void* mine = _Unwind_Find_FDE((char*)(void*)main + 8, &b);
  CHECK(mine && mine != outside && b.func == (void*)main);
  /* main is called by the C library, which counts as outside here */
  CHECK(_Unwind_Backtrace(step, NULL) == _URC_END_OF_STACK);
  CHECK(frames == 2 && outside_frames == 1);
  /* the older way; every address in exactly one object */
  CHECK(ask(low).found == 1 && ask(high - 1).found == 1 && ask(low).header != ask(high).header);
  CHECK(ask(low - 1).found == 1 && ask(high).found == 1 && ask(0x400010).found == 1 && ask(0x7fff12345678).found == 1);
  CHECK(ask(high).header && ask(high).header == ask(low - 1).header && ask(high).header[0] == 1);
  if (!bad) puts("ok   ps5 unwind");
  return bad;
}
