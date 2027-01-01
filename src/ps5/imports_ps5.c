// SPDX-License-Identifier: GPL-3.0-or-later
/* The import table of the PS5, built from all src/ps5/<area>.def fragments.
 * scripts/check-fragments.py checks that nothing is missing or listed twice. */
#include <string.h>
#include "core.h"
#include "loader.h"

#define OWN(n) extern void own_##n(void) __asm__("ps5_" #n);
#define HOST(n) extern void host_##n(void) __asm__(#n);
#define STUB(n)
#define OPTIONAL(n)
#define DATA(n) __attribute__((weak)) void* ps5_data_##n;
#include "fragments.inc"
#undef OWN
#undef HOST
#undef STUB
#undef OPTIONAL
#undef DATA

typedef struct { const char* name; const char* area; int kind; void* addr; } entry;
#define OWN(n) {#n, AREA, K_OWN, (void*)own_##n},
#define HOST(n) {#n, AREA, K_PASS, (void*)host_##n},
#define STUB(n) {#n, AREA, K_REFUSE, NULL},
#define OPTIONAL(n) {#n, AREA, K_OPTIONAL, NULL},
#define DATA(n) {#n, AREA, K_DATA, (void*)&ps5_data_##n},
static const entry table[] = {
#include "fragments.inc"
};
#define ENTRIES (sizeof table / sizeof *table)

int g_allow_unlisted; /* PC only */
void imports_open_libs(const char* sdl_path) { (void)sdl_path; }

static const entry* find(const char* name) {
  for (size_t i = 0; i < ENTRIES; ++i) if (!strcmp(table[i].name, name)) return &table[i];
  return NULL;
}

/* One stub per name, kept for good: addresses compare equal, and threads left over
 * from an earlier test program still find the right function. Images stay mapped. */
static struct { const char* name; void* addr; } bound[MAX_SLOTS];
static size_t nbound;
static void* remember(const char* name, void* addr) {
  if (nbound < MAX_SLOTS) { bound[nbound].name = name; bound[nbound++].addr = addr; }
  return addr;
}

/* Called millions of times per second: bound without a stub, so they cost nothing
 * extra and do not push the interesting calls out of the ring. */
static int is_hot(const char* name) {
  if (core_debug() && !strncmp(name, "pthread_mutex", 13)) return 0; /* for the reports of hanging threads */
  static const char* const hot[] = {"memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "strcmp", "strncmp", "strchr", "malloc", "calloc",
    "realloc", "free", "pthread_mutex_lock", "pthread_mutex_unlock", "pthread_mutex_trylock", "pthread_getspecific", "pthread_self", "__errno_location",
    "__tls_get_addr", "clock_gettime", "sin", "cos", "sinf", "cosf", "sincosf", "sincos", "tanf", "tan", "asinf", "acosf", "atan2f", "atan2", "atanf", "powf",
    "pow", "expf", "exp", "logf", "log", "fmodf", "fmod", "floor", "ceilf", "truncf", "roundf", "modff", "ldexpf", "__ctype_b_loc", "__ctype_tolower_loc", "__ctype_toupper_loc"};
  for (size_t i = 0; i < sizeof hot / sizeof *hot; ++i) if (!strcmp(hot[i], name)) return 1;
  return 0;
}

void* import_bind(const image* im, uint32_t i) {
  const Elf64_Sym* s = &im->symtab[i];
  const char* name = im->strtab + s->st_name;
  const image* owner = NULL;
  int type = STT_FUNC;
  void* p = image_export(name, im, &owner, &type);
  if (p) return p; /* between libssl, libcrypto and the program: direct */
  for (size_t k = 0; k < nbound; ++k) if (!strcmp(bound[k].name, name)) return bound[k].addr;
  const entry* e = find(name);
  if (!e && ELF64_ST_BIND(s->st_info) == STB_WEAK) return NULL;
  if (e && e->kind == K_OPTIONAL) return NULL;
  if (e && e->kind == K_DATA) return e->addr;
  /* A variable must never point to a stub: the PS5 ends the app at once, without a signal, when code is read. */
  if (ELF64_ST_TYPE(s->st_info) == STT_OBJECT) core_die("%s: the imported variable %s is in no fragment", im->name, name);
  if (!e) core_log("%s: import %s is in no fragment; stops when called", im->name, name);
  /* OpenGL directly as well, unless its calls are to be seen in crash reports */
  if (e && e->addr && (is_hot(name) || (name[0] == 'g' && name[1] == 'l' && !strcmp(e->area, "egl") && !core_debug()))) return remember(name, e->addr);
  return remember(name, slot_new(name, e ? e->area : "unlisted", e ? e->addr : NULL, e ? e->kind : K_REFUSE));
}

void* import_by_name(const char* name) {
  for (size_t k = 0; k < nbound; ++k) if (!strcmp(bound[k].name, name)) return bound[k].addr;
  const entry* e = find(name);
  if (!e || !e->addr) return NULL;
  if (is_hot(name)) return e->addr;
  return e->kind == K_DATA ? e->addr : remember(e->name, slot_new(e->name, e->area, e->addr, e->kind));
}
void* core_import(const char* name) { return import_by_name(name); }
void* core_stub(const char* name, void* target) { return slot_new(name, "run time", target, K_PASS); }
