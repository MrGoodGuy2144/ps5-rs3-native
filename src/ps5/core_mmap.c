// SPDX-License-Identifier: GPL-3.0-or-later
/* mmap and friends for the program. The memory comes from the program's heap
 * (direct memory); a mapping can be given back in parts, and its memory returns to
 * the heap when no part is left. Platform-neutral: tested on the PC as it is. */
#include <pthread.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "linux_core.h"

#define PAGE 16384ull
#define ROUND(n) (((n) + PAGE - 1) & ~(PAGE - 1))
#define FAILED ((void*)-1)
typedef struct region {
  struct region* next;
  uint8_t* base;
  size_t pages, left;  /* left: pages not yet unmapped */
  int odd;             /* some page is not read+write */
  uint8_t gone[];      /* one byte per page */
} region;
static region* g_regions[256]; /* by address / 1 MB; only the region's start */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static region* g_big;          /* regions over 1 MB: few, looked up one by one */

static void* fail(int e) { SELF_ERRNO(e); return FAILED; }
static region** bucket(const void* p, size_t pages) { return pages * PAGE > 1u << 20 ? &g_big : &g_regions[((uintptr_t)p >> 20) & 255]; }

/* The region that contains p; *link is where it hangs. Lock held. */
static region* find(const void* p, region*** link) {
  region** lists[3] = {&g_regions[((uintptr_t)p >> 20) & 255], &g_regions[(((uintptr_t)p >> 20) - 1) & 255], &g_big};
  for (int i = 0; i < 3; ++i)
    for (region** r = lists[i]; *r; r = &(*r)->next)
      if ((uint8_t*)p >= (*r)->base && (uint8_t*)p < (*r)->base + (*r)->pages * PAGE) { if (link) *link = r; return *r; }
  return NULL;
}

static int fill_from_file(uint8_t* p, size_t n, int fd, int64_t off) {
  while (n) {
    ssize_t k = pread(fd, p, n, off);
    if (k < 0) return -1;
    if (!k) break; /* behind the end of the file: zeros */
    p += k; off += k; n -= (size_t)k;
  }
  return 0;
}

void* ps5_mmap64(void* want, size_t bytes, int prot, int flags, int fd, int64_t off) {
  const size_t n = ROUND(bytes);
  if (!bytes || n < bytes || (off & 4095)) return fail(LINUX_EINVAL);
  const int file = !(flags & LINUX_MAP_ANONYMOUS);
  if (file && (flags & LINUX_MAP_SHARED) && (prot & 2)) {
    CORE_LOG_ONCE("mmap: a writable shared file mapping is not supported");
    return fail(LINUX_ENODEV);
  }
  uint8_t* p;
  if (flags & (LINUX_MAP_FIXED | LINUX_MAP_FIXED_NOREPLACE)) { /* only inside memory that came from here */
    pthread_mutex_lock(&g_lock);
    region* r = ((uintptr_t)want & (PAGE - 1)) ? NULL : find(want, NULL);
    size_t at = r ? (size_t)((uint8_t*)want - r->base) / PAGE : 0;
    int ok = r && at + n / PAGE <= r->pages && !(flags & LINUX_MAP_FIXED_NOREPLACE);
    for (size_t i = 0; ok && i < n / PAGE; ++i) ok = !r->gone[at + i];
    if (ok) r->odd = 1;
    pthread_mutex_unlock(&g_lock);
    if (!ok) { CORE_LOG_ONCE("mmap: refused a fixed address outside the program's mappings"); return fail(LINUX_ENOMEM); }
    p = want;
    if (core_protect(p, n, 3)) return fail(LINUX_ENOMEM);
    memset(p, 0, n);
    if (file && fill_from_file(p, n, fd, off)) return fail(linux_errno(errno));
    if (prot != 3 && core_protect(p, n, prot)) return fail(LINUX_ENOMEM);
    return p;
  }
  if (n >= (size_t)256 << 20) core_log("mmap: the program asks for %zu MB at once", n >> 20);
  region* r = ps5_calloc(1, sizeof *r + n / PAGE);
  p = r ? ps5_memalign(PAGE, n) : NULL;
  if (!p) { ps5_free(r); return fail(LINUX_ENOMEM); }
  memset(p, 0, n);
  if (file && fill_from_file(p, n, fd, off)) { int e = linux_errno(errno); ps5_free(p); ps5_free(r); return fail(e); }
  r->base = p;
  r->pages = r->left = n / PAGE;
  if (prot != 3) {
    r->odd = 1;
    if (core_protect(p, n, prot)) { core_protect(p, n, 3); ps5_free(p); ps5_free(r); return fail(LINUX_ENOMEM); }
  }
  pthread_mutex_lock(&g_lock);
  region** list = bucket(p, r->pages);
  r->next = *list;
  *list = r;
  pthread_mutex_unlock(&g_lock);
  return p;
}
void* ps5_mmap(void* want, size_t n, int prot, int flags, int fd, int64_t off) { return ps5_mmap64(want, n, prot, flags, fd, off); }

int ps5_munmap(void* at, size_t bytes) {
  uint8_t* p = at;
  size_t n = ROUND(bytes);
  if (!bytes || ((uintptr_t)p & (PAGE - 1))) { SELF_ERRNO(LINUX_EINVAL); return -1; }
  while (n) { /* the range may touch several mappings; holes are fine, as on Linux */
    region **link, *dead = NULL;
    pthread_mutex_lock(&g_lock);
    region* r = find(p, &link);
    size_t step = 1;
    if (r) {
      size_t first = (size_t)(p - r->base) / PAGE;
      step = r->pages - first < n / PAGE ? r->pages - first : n / PAGE;
      for (size_t i = first; i < first + step; ++i) if (!r->gone[i]) { r->gone[i] = 1; --r->left; }
      if (!r->left) { *link = r->next; dead = r; }
    }
    pthread_mutex_unlock(&g_lock);
    if (dead) {
      if (dead->odd) core_protect(dead->base, dead->pages * PAGE, 3);
      ps5_free(dead->base);
      ps5_free(dead);
    }
    p += step * PAGE;
    n -= step * PAGE;
  }
  return 0;
}

void* ps5_mremap(void* old, size_t old_bytes, size_t new_bytes, int flags, ...) {
  const size_t a = ROUND(old_bytes), b = ROUND(new_bytes);
  if (!new_bytes || !old_bytes || ((uintptr_t)old & (PAGE - 1)) || (flags & ~LINUX_MREMAP_MAYMOVE)) return fail(LINUX_EINVAL);
  pthread_mutex_lock(&g_lock);
  region* r = find(old, NULL);
  int known = r && (uint8_t*)old + a <= r->base + r->pages * PAGE, odd = r && r->odd;
  pthread_mutex_unlock(&g_lock);
  if (!known) return fail(LINUX_EFAULT);
  if (b <= a) { if (b < a) ps5_munmap((uint8_t*)old + b, a - b); return old; }
  if (!(flags & LINUX_MREMAP_MAYMOVE)) return fail(LINUX_ENOMEM);
  if (odd) { CORE_LOG_ONCE("mremap: a mapping with special protection cannot grow"); return fail(LINUX_ENOMEM); }
  void* p = ps5_mmap64(NULL, b, 3, LINUX_MAP_PRIVATE | LINUX_MAP_ANONYMOUS, -1, 0);
  if (p == FAILED) return p;
  memcpy(p, old, a);
  ps5_munmap(old, a);
  return p;
}

int ps5_mprotect(void* p, size_t bytes, int prot) {
  if (((uintptr_t)p & (PAGE - 1)) || (prot & ~7)) {
    CORE_LOG_ONCE("mprotect: address not on a 16 KB page, or unknown protection %#x", prot);
    SELF_ERRNO(LINUX_EINVAL);
    return -1;
  }
  if (!bytes) return 0;
  pthread_mutex_lock(&g_lock);
  region* r = find(p, NULL);
  if (r) r->odd = 1;
  pthread_mutex_unlock(&g_lock);
  if (core_protect(p, ROUND(bytes), prot)) { SELF_ERRNO(LINUX_EACCES); return -1; }
  return 0;
}

int ps5_madvise(void* p, size_t bytes, int advice) {
  if ((uintptr_t)p & (PAGE - 1)) { SELF_ERRNO(LINUX_EINVAL); return -1; }
  if (advice == LINUX_MADV_DONTNEED) { /* the program may count on zeros afterwards */
    pthread_mutex_lock(&g_lock);
    region* r = find(p, NULL);
    int ok = r && (uint8_t*)p + bytes <= r->base + r->pages * PAGE && !r->odd;
    pthread_mutex_unlock(&g_lock);
    if (!ok) { SELF_ERRNO(LINUX_EINVAL); return -1; }
    memset(p, 0, ROUND(bytes));
    return 0;
  }
  /* 0-3 normal/random/sequential/willneed, 8 free, 12-17 merging, huge pages, core dumps: hints without effect here */
  if ((advice >= 0 && advice <= 3) || advice == 8 || (advice >= 12 && advice <= 17)) return 0;
  SELF_ERRNO(LINUX_EINVAL);
  return -1;
}
int ps5_mlock(const void* p, size_t n) { /* direct memory is never moved out */
  pthread_mutex_lock(&g_lock);
  region* r = find(p, NULL);
  int ok = r && (const uint8_t*)p + n <= r->base + r->pages * PAGE;
  pthread_mutex_unlock(&g_lock);
  if (!ok) SELF_ERRNO(LINUX_ENOMEM);
  return ok ? 0 : -1;
}
