// SPDX-License-Identifier: GPL-3.0-or-later
#include <sys/mman.h>
#include "loader.h"

void* plat_reserve(size_t size) {
  uint8_t* p = mmap(NULL, size + LDR_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED) return NULL;
  uint8_t* a = (uint8_t*)(((uintptr_t)p + LDR_PAGE - 1) & ~(uintptr_t)(LDR_PAGE - 1));
  if (a != p) munmap(p, (size_t)(a - p));
  size_t tail = (size_t)(p + size + LDR_PAGE - (a + size));
  if (tail) munmap(a + size, tail);
  return a;
}

int plat_protect(void* p, size_t size, int prot) {
  return mprotect(p, size, (prot & PP_R ? PROT_READ : 0) | (prot & PP_W ? PROT_WRITE : 0) |
                               (prot & PP_X ? PROT_EXEC : 0));
}
