// SPDX-License-Identifier: GPL-3.0-or-later
/* Direct memory for heap, program images and large mappings. */
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>
#include "core_internal.h"
#include "sce.h"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static size_t g_total;

void* core_direct_alloc(size_t bytes, const char* what) {
  const size_t align = (size_t)64 << 10, size = (bytes + align - 1) & ~(align - 1);
  int64_t physical = -1;
  void* base = (void*)0x1000000000; /* a hint; the system takes the next free place */
  int32_t e = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, align, 12, &physical);
  if (!e) {
    e = sceKernelMapDirectMemory(&base, size, PROT_READ | PROT_WRITE, 0, physical, align);
    if (e) sceKernelReleaseDirectMemory(physical, size);
  }
  if (e) { core_log_sync("no direct memory for %s: %zu KB, error %#x, %zu MB taken so far", what, size >> 10, (unsigned)e, g_total >> 20); return NULL; }
  memset(base, 0, size); /* it comes with old contents */
  pthread_mutex_lock(&g_lock);
  g_total += size;
  size_t total = g_total;
  pthread_mutex_unlock(&g_lock);
  core_log("direct memory: %zu KB for %s at %p, %zu MB in all", size >> 10, what, base, total >> 20);
  return base;
}
void core_memory_open(void) {
  size_t flexible = 0;
  sceKernelAvailableFlexibleMemorySize(&flexible);
  core_log("memory: %lld MB direct in all, %zu MB flexible free", (long long)sceKernelGetDirectMemorySize() >> 20, flexible >> 20);
}
