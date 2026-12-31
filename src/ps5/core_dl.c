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

int ps5_dl_iterate_phdr(int (*cb)(struct linux_dl_phdr_info*, size_t, void*), void* data) {
  int r = 0;
  for (int i = 0; i < g_nimages && !r; ++i) {
    size_t tls = i ? 0 : tls_size(&g_images[0]); /* only the program may have thread variables */
    struct linux_dl_phdr_info x = {.dlpi_addr = (uint64_t)g_images[i].base, .dlpi_name = i ? g_images[i].path : "",
                                   .dlpi_phdr = g_images[i].phdr, .dlpi_phnum = (uint16_t)g_images[i].phnum, .dlpi_adds = (uint64_t)g_nimages,
                                   .dlpi_tls_modid = tls ? 1 : 0, .dlpi_tls_data = tls ? (char*)guest_self() - tls : NULL};
    r = cb(&x, sizeof x, data);
  }
  return r;
}
int ps5__dl_find_object(void* pc, struct linux_dl_find_object* out) {
  const image* im = image_from_addr(pc);
  if (!im) return -1;
  memset(out, 0, sizeof *out);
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
