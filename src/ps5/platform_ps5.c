// SPDX-License-Identifier: GPL-3.0-or-later
/* Memory for program images: anonymous read+write memory that mprotect() then
 * turns into code, as measured in docs/probe-tls-result.txt. */
#include <sys/mman.h>
#include "core_internal.h"
#include "loader.h"
#include "sce.h"

void* plat_reserve(size_t size) {
  size_t left = 0;
  sceKernelAvailableFlexibleMemorySize(&left);
  /* Flexible memory is small and the system libraries live on it: leave 128 MB. */
  if (left > size + ((size_t)128 << 20)) {
    void* p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p != MAP_FAILED && !((uintptr_t)p & (LDR_PAGE - 1))) return p;
    core_log("mmap of %zu KB for an image failed, using direct memory", size >> 10);
  }
  return core_direct_alloc(size, "program image");
}

int core_protect(void* p, size_t size, int prot) { return sceKernelMprotect(p, size, prot) ? -1 : 0; }
int plat_protect(void* p, size_t size, int prot) {
  int q = (prot & PP_R ? PROT_READ : 0) | (prot & PP_W ? PROT_WRITE : 0) | (prot & PP_X ? PROT_EXEC : 0);
  return core_protect(p, size, q);
}
