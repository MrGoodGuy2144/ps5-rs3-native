/* rs2client's unwinder (GCC 9) finds its tables with dl_iterate_phdr; the PC's
 * newer one uses _dl_find_object. This finder replaces the newer one, so that
 * the old way is tested too. */
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <link.h>
#include <stdexcept>
struct bases { void *t, *d, *func; };
struct query { uintptr_t pc; const void* fde; void* func; };
static int calls;
static int look(dl_phdr_info* i, size_t, void* p) {
  query* q = (query*)p; bool in = false; const uint8_t* h = nullptr;
  for (int k = 0; k < i->dlpi_phnum; k++) { auto& s = i->dlpi_phdr[k]; uintptr_t a = i->dlpi_addr + s.p_vaddr;
    if (s.p_type == PT_LOAD && q->pc >= a && q->pc < a + s.p_memsz) in = true; if (s.p_type == PT_GNU_EH_FRAME) h = (const uint8_t*)a; }
  if (!in || !h || h[2] != 3 || h[3] != 0x3b) return in; /* udata4 count, sorted sdata4 table */
  uint32_t n = *(uint32_t*)(h + 8); const int32_t* t = (const int32_t*)(h + 12); int32_t want = (int32_t)(q->pc - (uintptr_t)h);
  for (uint32_t k = 0; k < n && t[2 * k] <= want; k++) q->func = (void*)(h + t[2 * k]), q->fde = h + t[2 * k + 1];
  return 1;
}
extern "C" const void* _Unwind_Find_FDE(void* pc, bases* b) { calls++; query q = {(uintptr_t)pc, nullptr, nullptr}; dl_iterate_phdr(look, &q); b->t = b->d = nullptr; b->func = q.func; return q.fde; }
struct D { ~D() { printf("~ "); } };
static int deep(int n) { D d; if (!n) throw std::runtime_error("deep"); return deep(n - 1) + 1; }
static int cmp(const void*, const void*) { throw 42; }
int main() {
  for (int i = 0; i < 3; i++) try { deep(4); } catch (std::exception& e) { printf("caught %s\n", e.what()); }
  int v[3] = {3, 1, 2};
  try { qsort(v, 3, sizeof *v, cmp); } catch (int i) { printf("through qsort %d\n", i); }
  printf("finder used %d\n", calls > 0);
}
