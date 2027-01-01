// SPDX-License-Identifier: GPL-3.0-or-later
/* Direct memory for heap, program images and large mappings. */
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>
#include "core_internal.h"
#include "sce.h"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static struct { void* base; size_t size; int64_t physical; const char* what; } g_blocks[512];
static int g_nblocks;
static size_t g_total;

/* Program and graphics driver share about 11.7 GB and grow as needed. So that neither can starve the other: the driver
 * gets at most 6 GB, and the program leaves it 2 GB. */
#define DRIVER_MOST ((size_t)6 << 30)
#define DRIVER_KEPT ((size_t)2 << 30)
static size_t g_driver;

int core_direct_driver(int64_t bytes) {
  pthread_mutex_lock(&g_lock);
  size_t before = g_driver;
  int bad = bytes > 0 && g_driver + (size_t)bytes > DRIVER_MOST;
  if (!bad) g_driver += (size_t)bytes;
  size_t now = g_driver, ours = g_total;
  pthread_mutex_unlock(&g_lock);
  if (now > before && now >> 29 != before >> 29) core_log("direct memory: graphics driver %zu MB, program and app %zu MB", now >> 20, ours >> 20);
  return bad ? -1 : 0;
}
void core_direct_numbers(size_t* ours, size_t* driver, size_t* all) {
  pthread_mutex_lock(&g_lock);
  *ours = g_total;
  *driver = g_driver;
  pthread_mutex_unlock(&g_lock);
  *all = (size_t)sceKernelGetDirectMemorySize();
}

void* core_direct_map(size_t bytes, size_t align, const char* what) {
  const size_t unit = (size_t)64 << 10, big = (size_t)2 << 20, size = (bytes + unit - 1) & ~(unit - 1);
  if (align < unit) align = unit;
  if (size >= big && align < big) align = big; /* lets the system use large pages */
  int64_t physical = -1;
  void* base = (void*)0x1000000000; /* a hint; the system takes the next free place */
  pthread_mutex_lock(&g_lock);
  int32_t e = g_nblocks == sizeof g_blocks / sizeof *g_blocks ? -1 : 0;
  if (!e && g_total + size + (g_driver < DRIVER_KEPT ? DRIVER_KEPT - g_driver : 0) + g_driver > (size_t)sceKernelGetDirectMemorySize()) e = -2; /* the driver's part */
  if (!e) e = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), size, align < big ? align : big, 12, &physical);
  if (!e) {
    e = sceKernelMapDirectMemory(&base, size, PROT_READ | PROT_WRITE, 0, physical, align);
    if (e) sceKernelReleaseDirectMemory(physical, size);
  }
  if (!e) {
    g_blocks[g_nblocks].base = base;
    g_blocks[g_nblocks].size = size;
    g_blocks[g_nblocks].what = what;
    g_blocks[g_nblocks++].physical = physical;
    g_total += size;
  }
  size_t total = g_total;
  pthread_mutex_unlock(&g_lock);
  if (e) { core_log_sync("no direct memory for %s: %zu KB, error %#x, %zu MB taken so far", what, size >> 10, (unsigned)e, total >> 20); return NULL; }
  core_log("direct memory: %zu KB for %s at %p, %zu MB in all", size >> 10, what, base, total >> 20);
  return base;
}

int core_direct_unmap(void* base, size_t bytes) {
  int64_t physical = -1;
  size_t size = 0;
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < g_nblocks; ++i) if (g_blocks[i].base == base) {
    physical = g_blocks[i].physical;
    size = g_blocks[i].size;
    g_blocks[i] = g_blocks[--g_nblocks];
    g_total -= size;
    break;
  }
  pthread_mutex_unlock(&g_lock);
  if (!size || bytes > size) { core_log("direct memory: %p (%zu bytes) is not one of our blocks", base, bytes); return -1; }
  /* Releasing the physical memory also removes the mapping. */
  int32_t e = sceKernelReleaseDirectMemory(physical, size);
  if (e) core_log("direct memory: release of %p failed, error %#x", base, (unsigned)e);
  return e ? -1 : 0;
}

/* For reading memory that another thread may give back: between hold and release it stays. */
int core_direct_block(int i, const uint8_t** base, size_t* size, const char** what) {
  pthread_mutex_lock(&g_lock);
  int there = i < g_nblocks;
  if (there) { *base = g_blocks[i].base; *size = g_blocks[i].size; *what = g_blocks[i].what; }
  pthread_mutex_unlock(&g_lock);
  return there;
}
int core_direct_hold(const void* p, size_t bytes) { /* 0: not (or no longer) inside one block; then nothing is held */
  uintptr_t a = (uintptr_t)p;
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < g_nblocks; ++i) {
    uintptr_t b = (uintptr_t)g_blocks[i].base;
    if (a >= b && a - b <= g_blocks[i].size && g_blocks[i].size - (a - b) >= bytes) return 1;
  }
  pthread_mutex_unlock(&g_lock);
  return 0;
}
void core_direct_release(void) { pthread_mutex_unlock(&g_lock); }

void* core_direct_alloc(size_t bytes, const char* what) {
  void* p = core_direct_map(bytes, 0, what);
  if (p) memset(p, 0, bytes); /* it comes with old contents */
  return p;
}
void core_memory_open(void) {
  size_t flexible = 0;
  sceKernelAvailableFlexibleMemorySize(&flexible);
  core_log("memory: %lld MB direct in all, %zu MB flexible free", (long long)sceKernelGetDirectMemorySize() >> 20, flexible >> 20);
}
