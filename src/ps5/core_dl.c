// SPDX-License-Identifier: GPL-3.0-or-later
/* dlopen family over the images we loaded, and what C++ exceptions need. */
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "core_internal.h"
#include "linux_core.h"
#include "loader.h"

#define FOR_DEFAULT ((void*)0)
#define FOR_NEXT ((void*)-1)
static __thread char* t_error;
static __thread char t_text[200];

static int is_image(const void* h) { return h >= (void*)g_images && h < (void*)(g_images + g_nimages); }
static void* fail(const char* fmt, const char* name) { snprintf(t_text, sizeof t_text, fmt, name); t_error = t_text; return NULL; }

void* ps5_dlopen(const char* name, int flags) {
  (void)flags;
  if (!name) return &g_images[0];
  const char* slash = strrchr(name, '/');
  for (int i = 1; i < g_nimages; ++i) if (!strcmp(slash ? slash + 1 : name, g_images[i].name)) return &g_images[i];
  core_log("dlopen: no library %.120s", name);
  return fail("%s: cannot open shared object file: No such file or directory", name);
}
int ps5_dlclose(void* h) {
  if (is_image(h)) return 0;
  fail("%s", "invalid handle");
  return -1;
}
void* ps5_dlsym(void* h, const char* name) {
  void* p = NULL;
  if (h != FOR_DEFAULT && h != FOR_NEXT && !is_image(h)) return fail("%s", "invalid handle");
  /* FOR_NEXT: the program exports a wrapper itself and asks for the system's function. */
  if (h != FOR_NEXT) p = image_export(name, NULL, NULL, NULL);
  if (!p) p = core_import(name);
  if (p) return p;
  core_log("dlsym: no %.120s", name);
  return fail("undefined symbol: %s", name);
}
char* ps5_dlerror(void) { char* e = t_error; t_error = NULL; return e; }

int ps5_dladdr(const void* addr, struct linux_dl_info* out) {
  const image* im = image_from_addr(addr);
  if (!im) return 0;
  const Elf64_Sym* s = image_nearest(im, addr);
  out->dli_fname = im->path;
  out->dli_fbase = im->base;
  out->dli_sname = s ? im->strtab + s->st_name : NULL;
  out->dli_saddr = s ? im->base + s->st_value : NULL;
  return 1;
}

static size_t tls_size(const image* im) {
  for (int i = 0; i < im->phnum; ++i)
    if (im->phdr[i].p_type == PT_TLS) { size_t a = im->phdr[i].p_align ? im->phdr[i].p_align : 1; return (im->phdr[i].p_memsz + a - 1) & ~(a - 1); }
  return 0;
}

/* Unwinding (C++ exceptions, backtraces) ends at the first frame outside the program.
 * Without unwind data for such a frame, the program's unwinder reads the code there to
 * look for a signal frame, and the PS5 ends the app at once when our code is read. So
 * every address outside the images gets a description that says "outermost frame". */
static struct __attribute__((packed)) {
  uint8_t version, pointer_kind, count_kind, table_kind; /* .eh_frame_hdr without a search table */
  const void* frames;
} g_outside_header;
static struct __attribute__((packed, aligned(8))) {
  uint32_t cie_size, cie_id;
  uint8_t cie[12];     /* version 1, no augmentation, factors 1 and -8, return address in 16; CFA = rsp+8, 16 undefined */
  uint32_t fde_size, fde_back;
  uint64_t from, bytes;
  uint32_t end;
} g_outside = {16, 0, {1, 0, 1, 0x78, 16, 0x0c, 7, 8, 0x07, 16, 0, 0}, 20, 24, 1, ~0ull >> 1, 0};
static const void* outside_header(void) {
  g_outside_header.frames = &g_outside;
  __atomic_store_n(&g_outside_header.version, 1, __ATOMIC_RELEASE); /* kinds 0: plain addresses */
  g_outside_header.count_kind = g_outside_header.table_kind = 0xff; /* not there */
  return &g_outside_header;
}
/* Our own code has real unwind data, so exceptions pass through qsort and the like.
 * The PC test sets these itself. */
extern const char __rs3n_text_start[] __attribute__((weak)), __eh_frame_hdr_start[] __attribute__((weak));

/* Program headers for the unwinder: ours, and "outermost frame" for all the rest.
 * The ranges never overlap the images: unwinders remember them. */
enum { OWN_PHDRS = 2, OUTSIDE_PHDRS = 4 };
static int own_phdr(Elf64_Phdr* p) {
  memset(p, 0, OWN_PHDRS * sizeof *p);
  if (!__eh_frame_hdr_start) return 0;
  p[0].p_type = PT_LOAD;
  p[0].p_vaddr = (uint64_t)__rs3n_text_start;
  p[0].p_memsz = (uint64_t)(__eh_frame_hdr_start - __rs3n_text_start);
  p[1].p_type = PT_GNU_EH_FRAME;
  p[1].p_vaddr = (uint64_t)__eh_frame_hdr_start;
  return OWN_PHDRS;
}
static int outside_phdr(Elf64_Phdr* p) {
  uint64_t at = 0x4000, images = ~0ull, images_end = 0;
  for (int i = 0; i < g_nimages; ++i) {
    uint64_t a = (uint64_t)g_images[i].base, b = a + g_images[i].span;
    if (a < images) images = a;
    if (b > images_end) images_end = b;
  }
  if (!images_end) return 0;
  uint64_t taken[2][2] = {{images, images_end}, {(uint64_t)__rs3n_text_start, (uint64_t)__eh_frame_hdr_start}};
  int first = __eh_frame_hdr_start && taken[1][0] < taken[0][0], n = 0;
  memset(p, 0, OUTSIDE_PHDRS * sizeof *p);
  for (int k = 0; k < 3; ++k) {
    const uint64_t* t = k < 2 && (k ? !first : first) == 1 ? taken[1] : taken[0];
    uint64_t end = k == 2 ? 1ull << 47 : t[0];
    if (k < 2 && !t[1]) continue; /* no code of ours (PC) */
    if (end > at) { p[n].p_type = PT_LOAD; p[n].p_vaddr = at; p[n++].p_memsz = end - at; }
    if (k < 2) at = t[1];
  }
  p[n].p_type = PT_GNU_EH_FRAME;
  p[n].p_vaddr = (uint64_t)outside_header();
  p[n++].p_memsz = sizeof g_outside_header;
  return n;
}

int ps5_dl_iterate_phdr(int (*cb)(struct linux_dl_phdr_info*, size_t, void*), void* data) {
  int r = 0;
  for (int i = 0; i < g_nimages && !r; ++i) {
    size_t tls = i ? 0 : tls_size(&g_images[0]); /* only the program may have thread variables */
    struct linux_dl_phdr_info x = {.dlpi_addr = (uint64_t)g_images[i].base, .dlpi_name = i ? g_images[i].path : "",
                                   .dlpi_phdr = g_images[i].phdr, .dlpi_phnum = (uint16_t)g_images[i].phnum, .dlpi_adds = (uint64_t)g_nimages,
                                   .dlpi_tls_modid = tls ? 1 : 0, .dlpi_tls_data = tls ? (char*)guest_self() - tls : NULL};
    r = cb(&x, sizeof x, data);
  }
  for (int k = 0; k < 2 && !r; ++k) {
    Elf64_Phdr list[OUTSIDE_PHDRS];
    int n = k ? outside_phdr(list) : own_phdr(list);
    struct linux_dl_phdr_info x = {.dlpi_name = k ? "ps5" : "ps5-app", .dlpi_phdr = list, .dlpi_phnum = (uint16_t)n, .dlpi_adds = (uint64_t)g_nimages};
    if (n) r = cb(&x, sizeof x, data);
  }
  return r;
}
int ps5__dl_find_object(void* pc, struct linux_dl_find_object* out) {
  const image* im = image_from_addr(pc);
  memset(out, 0, sizeof *out);
  if (!im) {
    int own = __eh_frame_hdr_start && (const char*)pc >= __rs3n_text_start && (const char*)pc < __eh_frame_hdr_start;
    out->map_start = own ? (void*)(uintptr_t)__rs3n_text_start : NULL;
    out->map_end = own ? (void*)(uintptr_t)__eh_frame_hdr_start : (void*)~0ull;
    out->eh_frame = (void*)(uintptr_t)(own ? (const void*)__eh_frame_hdr_start : outside_header());
    return 0;
  }
  out->map_start = im->base;
  out->map_end = im->base + im->span;
  for (int i = 0; i < im->phnum; ++i)
    if (im->phdr[i].p_type == PT_GNU_EH_FRAME) out->eh_frame = im->base + im->phdr[i].p_vaddr;
  return out->eh_frame ? 0 : -1;
}

void* ps5___tls_get_addr(const struct linux_tls_index* i) {
  if (i->module != 1) core_die("__tls_get_addr for module %lu", (unsigned long)i->module);
  return (char*)guest_self() - tls_size(&g_images[0]) + i->offset;
}
