// SPDX-License-Identifier: GPL-3.0-or-later
/* In-process loader for unmodified Linux x86-64 programs: shared declarations.
 * The overall idea (load the image ourselves, route every import through a
 * named stub, never touch the program's code) follows slx by ZackBeal
 * (GPL-3.0-or-later). Unlike slx, %fs is never switched: see tls.c. */
#pragma once
#include <elf.h>
#include <link.h>
#include <stddef.h>
#include <stdint.h>

#ifndef DT_RELR /* names that FreeBSD's headers do not have */
#define DT_RELR 36
#endif
#ifndef R_X86_64_JUMP_SLOT
#define R_X86_64_JUMP_SLOT 7
#endif

#define LDR_PAGE 16384u         /* PS5 page size; also used on the PC so that it is tested */
#define GUEST_TLS_SIZE 0xfca0u  /* PT_TLS memsz of rs2client */
#define GUEST_TP_SLOT (-0xfca8) /* %fs offset of our copy of the thread pointer, see fsredirect.c */
#ifndef GUEST_TLS_EXTRA
#define GUEST_TLS_EXTRA 0u      /* S: extra room at the low end, for the PS5 */
#endif

/* ---- pageprot.c: one protection per page from byte-granular segments ---- */
enum { PP_R = 1, PP_W = 2, PP_X = 4 };
typedef struct { uint64_t start, end; int prot; } pp_range;
/* Fills prot[0..npages): union of all ranges that touch the page. A page loses
 * PP_W when all of its writable bytes lie inside `relro` (may be NULL).
 * Returns the number of pages that would need W and X together. */
size_t pp_compute(const pp_range* r, size_t n, const pp_range* relro,
                  uint64_t page, uint8_t* prot, size_t npages);

/* ---- platform_*.c: the only code that knows how memory is obtained ---- */
void* plat_reserve(size_t size);                    /* zeroed, read+write, LDR_PAGE aligned */
int plat_protect(void* p, size_t size, int prot);   /* prot in PP_* */

/* ---- image.c ---- */
typedef struct image {
  char name[64];          /* soname used for lookups */
  char path[512];
  uint8_t* base;
  uint64_t span;
  const Elf64_Phdr* phdr; /* inside the mapped image */
  int phnum;
  void* entry;
  const Elf64_Dyn* dyn;
  const char* strtab;
  const Elf64_Sym* symtab;
  uint32_t nsyms;
  const uint16_t* versym;
  const Elf64_Verneed* verneed;
  const Elf64_Rela *rela, *jmprel;
  size_t nrela, njmprel;
  void (*init)(void);
  void (**init_array)(int, char**, char**);
  size_t ninit;
  void (*fini)(void);
  void (**fini_array)(void);
  size_t nfini;
  int fini_ready;         /* constructors have run */
} image;

#define MAX_IMAGES 8
extern image g_images[MAX_IMAGES];  /* [0] is the program */
extern int g_nimages;

image* image_load(const char* path);    /* map one file; stops the process on error */
void image_relocate(image* im);         /* after all images are mapped */
void image_protect(image* im);
void image_run_init(image* im, int argc, char** argv, char** envp);
void image_run_fini(image* im);
image* image_from_addr(const void* p);
void* image_export(const char* name, const image* skip, const image** owner, int* type);
const Elf64_Sym* image_nearest(const image* im, const void* p);

/* ---- imports.c ---- */
enum { K_PASS, K_OWN, K_REFUSE, K_DATA, K_OPTIONAL };
extern int g_allow_unlisted;     /* tests only: unknown names come from the PC's libc */
void imports_open_libs(const char* sdl_path);
/* Address for one import. Always callable: unknown names give a stub that stops
 * the program and prints the name when it is first called. */
void* import_bind(const image* im, uint32_t symidx);
void* import_by_name(const char* name);  /* for dlsym: NULL when unknown */
void* host_symbol(const char* name);     /* the PC function behind an OWN entry */

/* ---- stubs.S / trace.c ---- */
#define MAX_SLOTS 2048
#define MAX_THREADS 256
extern int g_trace;
void* slot_new(const char* name, const char* from, void* target, int kind);
void trace_init(const char* dir);
void trace_thread_begin(void* start, void* arg);    /* new thread identity for this %fs */
void trace_args(const char* key_fmt, ...) __attribute__((format(printf, 1, 2)));
void trace_args_range(long long value, const char* key_fmt, ...) __attribute__((format(printf, 2, 3)));
void trace_dump(void);
void* trace_wrap(const char* name, void* real); /* trace_args.c: argument logger or `real` */

/* ---- own.c ---- */
extern char** g_envp;
extern const char* g_guest_path;

/* ---- tls.c ---- */
void tls_check(void);
void tls_check_image(const image* im);
void guest_thread_enter(void);   /* before any program code on a thread */

/* ---- fsredirect.c ---- */
void image_redirect_fs(image* im);

void ldr_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
_Noreturn void ldr_die(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
