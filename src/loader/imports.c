// SPDX-License-Identifier: GPL-3.0-or-later
/* Binds import names to addresses with the table in imports.def. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <string.h>
#include "loader.h"

/* The own_ functions are only referenced by address here. */
#define PASS(lib, n)
#define DATA(lib, n)
#define OPTIONAL(n)
#define OWN(lib, n) extern void own_##n(void);
#define REFUSE(lib, n) extern void own_##n(void);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wbuiltin-declaration-mismatch"
#include "imports.def"
#undef PASS
#undef DATA
#undef OPTIONAL
#undef OWN
#undef REFUSE

typedef struct { const char* name; int lib; int kind; void* own; } entry;
enum { libc, libm, libz, sdl, egl, gl, ldso, NLIBS };
static const char* const lib_file[NLIBS] = {"libc.so.6", "libm.so.6", "libz.so.1", NULL, "libEGL.so.1", "libOpenGL.so.0", "ld-linux-x86-64.so.2"};
static void* lib_handle[NLIBS];
#define PASS(lib, n) {#n, lib, K_PASS, NULL},
#define DATA(lib, n) {#n, lib, K_DATA, NULL},
#define OPTIONAL(n) {#n, libc, K_OPTIONAL, NULL},
#define OWN(lib, n) {#n, lib, K_OWN, (void*)own_##n},
#define REFUSE(lib, n) {#n, lib, K_REFUSE, (void*)own_##n},
static const entry table[] = {
#include "imports.def"
};
#pragma GCC diagnostic pop

extern void* __tls_get_addr(void*);

int g_allow_unlisted;
static const char* g_sdl_path;

void imports_open_libs(const char* sdl_path) { g_sdl_path = sdl_path; }

/* Opened on first use, so that small test programs do not load SDL and EGL. */
static void* lib(int i) {
  if (!lib_handle[i]) {
    const char* f = i == sdl && g_sdl_path ? g_sdl_path : i == sdl ? "libSDL2-2.0.so.0" : lib_file[i];
    lib_handle[i] = dlopen(f, RTLD_NOW | RTLD_GLOBAL);
    if (!lib_handle[i]) ldr_die("cannot open %s: %s", f, dlerror());
  }
  return lib_handle[i];
}

static const entry* find(const char* name) {
  for (size_t i = 0; i < sizeof table / sizeof *table; ++i) if (!strcmp(table[i].name, name)) return &table[i];
  return NULL;
}

/* The exact symbol version matters on the PC: glibc still carries old variants. */
static void* host_find(int l, const char* name, const char* version) {
  void* p = version ? dlvsym(lib(l), name, version) : NULL;
  return p ? p : dlsym(lib(l), name);
}

static const char* symbol_version(const image* im, uint32_t i) {
  if (!im->versym || !im->verneed) return NULL;
  uint16_t want = im->versym[i] & 0x7fff;
  for (const Elf64_Verneed* n = im->verneed; want > 1;) {
    const Elf64_Vernaux* a = (const Elf64_Vernaux*)((const char*)n + n->vn_aux);
    for (int k = 0; k < n->vn_cnt; ++k, a = (const Elf64_Vernaux*)((const char*)a + a->vna_next))
      if ((a->vna_other & 0x7fff) == want) return im->strtab + a->vna_name;
    if (!n->vn_next) break;
    n = (const Elf64_Verneed*)((const char*)n + n->vn_next);
  }
  return NULL;
}

/* One stub per name for all images, so that addresses compare equal. */
static struct { const char* name; void* addr; } bound[MAX_SLOTS];
static size_t nbound;
static void* remember(const char* name, void* addr) {
  if (nbound < MAX_SLOTS) { bound[nbound].name = name; bound[nbound++].addr = addr; }
  return addr;
}
static void* function(const char* name, const char* from, void* target, int kind) {
  if (g_trace) target = trace_wrap(name, target);
  return remember(name, g_trace || !target ? slot_new(name, from, target, kind) : target);
}

void* import_bind(const image* im, uint32_t i) {
  const Elf64_Sym* s = &im->symtab[i];
  const char* name = im->strtab + s->st_name;
  for (size_t k = 0; k < nbound; ++k) if (!strcmp(bound[k].name, name)) return bound[k].addr;
  const char* version = symbol_version(im, i);

  /* Another loaded image (libcrypto, libssl) comes first, like in the system loader.
   * The program's own pthread_create export is for the PC's libraries only. */
  const image* owner = NULL;
  int type = STT_FUNC;
  void* p = image_export(name, im, &owner, &type);
  if (p && type == STT_OBJECT) return remember(name, p); /* e.g. libssl uses ASN.1 tables of libcrypto */
  if (p) return function(name, owner->name, p, K_PASS);

  const entry* e = find(name);
  if (!e && g_allow_unlisted && (p = host_find(libc, name, version))) {
    if (ELF64_ST_TYPE(s->st_info) == STT_OBJECT) return p;
    return function(name, "unlisted", p, K_PASS);
  }
  if (!e) {
    if (ELF64_ST_BIND(s->st_info) == STB_WEAK) return NULL;
    ldr_log("%s: import %s has no entry in imports.def; stops when called", im->name, name);
    return remember(name, slot_new(name, "missing", NULL, K_PASS));
  }
  if (e->kind == K_OPTIONAL) return NULL;
  if (e->kind == K_OWN || e->kind == K_REFUSE) return function(name, "loader", e->own, e->kind);
  p = host_find(e->lib, name, version);
  if (!p && !strcmp(name, "__tls_get_addr")) p = (void*)__tls_get_addr; /* glibc hides it from dlsym; no caller found in rs2client */
  if (e->kind == K_DATA) {
    if (!p) ldr_die("variable %s not found on this system", name);
    return p;
  }
  if (!p) ldr_log("%s: %s is listed but not on this system; stops when called", im->name, name);
  static const char* const lib_name[NLIBS] = {"libc", "libm", "libz", "SDL2", "EGL", "OpenGL", "ld.so"};
  return function(name, lib_name[e->lib], p, K_PASS);
}

void* import_by_name(const char* name) {
  for (size_t k = 0; k < nbound; ++k) if (!strcmp(bound[k].name, name)) return bound[k].addr;
  void* p = image_export(name, NULL, NULL, NULL);
  if (p) return p;
  const entry* e = find(name);
  if (!e || e->kind == K_OPTIONAL) return NULL;
  return e->own ? e->own : host_find(e->lib, name, NULL);
}

void* host_symbol(const char* name) {
  const entry* e = find(name);
  void* p = dlsym(lib(e ? e->lib : libc), name);
  if (!p) ldr_die("%s not found on this system", name);
  return p;
}
