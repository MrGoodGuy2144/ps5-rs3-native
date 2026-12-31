// SPDX-License-Identifier: GPL-3.0-or-later
/* Imports that need the loader's own version, and those that are refused. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "loader.h"

extern int g_keep_crash;

/* ---- start and exit ---- */
static void run_all_fini(void) {
  for (int i = 0; i < g_nimages; ++i) image_run_fini(&g_images[i]);
  trace_dump();
}

int own___libc_start_main(int (*main_fn)(int, char**, char**), int argc, char** argv,
                          int (*init)(int, char**, char**), void (*fini)(void),
                          void (*rtld_fini)(void), void* stack_end) {
  (void)rtld_fini; (void)stack_end;
  char** envp = argv + argc + 1;
  /* Registered first, so it runs after everything the program registers itself. */
  atexit(run_all_fini);
  for (int i = 1; i < g_nimages; ++i) image_run_init(&g_images[i], argc, argv, envp);
  if (init) { /* programs linked before glibc 2.34 bring their own init/fini */
    if (fini) atexit(fini);
    init(argc, argv, envp);
  } else image_run_init(&g_images[0], argc, argv, envp);
  int r = main_fn(argc, argv, envp);
  ldr_log("the program's main returned %d", r);
  trace_dump(); /* rs2client often crashes while exiting */
  exit(r);
}

/* ---- dynamic loading ---- */
static char g_dlerr[256];
static int g_dlerr_set;
static int is_image(const void* h) { return h >= (void*)g_images && h < (void*)(g_images + g_nimages); }

void* own_dlopen(const char* name, int flags) {
  if (!name) return &g_images[0];
  const char* slash = strrchr(name, '/');
  for (int i = 1; i < g_nimages; ++i) if (!strcmp(slash ? slash + 1 : name, g_images[i].name)) return &g_images[i];
  return dlopen(name, flags);
}
int own_dlclose(void* h) { return is_image(h) ? 0 : dlclose(h); }

void* own_dlsym(void* h, const char* name) {
  void* p = NULL;
  if (h != RTLD_DEFAULT && h != RTLD_NEXT && !is_image(h)) return dlsym(h, name);
  if (h == RTLD_NEXT || !(p = image_export(name, NULL, NULL, NULL))) {
    /* The program exports a wrapper and asks for the real one. */
    if (!strcmp(name, "pthread_create")) p = (void*)own_pthread_create;
    else p = import_by_name(name);
  }
  if (!p) p = dlsym(RTLD_DEFAULT, name);
  if (!p) { snprintf(g_dlerr, sizeof g_dlerr, "undefined symbol: %s", name); g_dlerr_set = 1; }
  return p;
}
char* own_dlerror(void) {
  if (g_dlerr_set) { g_dlerr_set = 0; return g_dlerr; }
  return dlerror();
}
int own_dladdr(const void* addr, Dl_info* out) {
  const image* im = image_from_addr(addr);
  if (!im) return dladdr(addr, out);
  const Elf64_Sym* s = image_nearest(im, addr);
  out->dli_fname = im->path;
  out->dli_fbase = im->base;
  out->dli_sname = s ? im->strtab + s->st_name : NULL;
  out->dli_saddr = s ? im->base + s->st_value : NULL;
  return 1;
}

/* C++ exceptions find their tables through this. Host libraries follow, so an
 * exception can also cross e.g. the PC's qsort. */
static int grab_counts(struct dl_phdr_info* i, size_t n, void* d) { (void)n; *(struct dl_phdr_info*)d = *i; return 1; }
int own_dl_iterate_phdr(int (*cb)(struct dl_phdr_info*, size_t, void*), void* data) {
  struct dl_phdr_info host = {0};
  dl_iterate_phdr(grab_counts, &host);
  for (int i = 0; i < g_nimages; ++i) {
    struct dl_phdr_info x = {.dlpi_addr = (Elf64_Addr)g_images[i].base, .dlpi_name = i ? g_images[i].path : "",
                             .dlpi_phdr = g_images[i].phdr, .dlpi_phnum = (Elf64_Half)g_images[i].phnum,
                             .dlpi_adds = host.dlpi_adds + (unsigned)g_nimages, .dlpi_subs = host.dlpi_subs};
    int r = cb(&x, sizeof x, data);
    if (r) return r;
  }
  return dl_iterate_phdr(cb, data);
}

/* Newer GCC runtimes (not rs2client's) ask glibc for one object instead. */
int own__dl_find_object(void* pc, struct dl_find_object* out) {
  const image* im = image_from_addr(pc);
  if (!im) return _dl_find_object(pc, out);
  memset(out, 0, sizeof *out);
  out->dlfo_map_start = im->base;
  out->dlfo_map_end = im->base + im->span;
  for (int i = 0; i < im->phnum; ++i)
    if (im->phdr[i].p_type == PT_GNU_EH_FRAME) out->dlfo_eh_frame = im->base + im->phdr[i].p_vaddr;
  return out->dlfo_eh_frame ? 0 : -1;
}

/* ---- files ---- */
ssize_t own_readlink(const char* path, char* buf, size_t n) {
  if (strcmp(path, "/proc/self/exe")) return readlink(path, buf, n);
  size_t len = strlen(g_guest_path);
  if (len > n) len = n;
  memcpy(buf, g_guest_path, len);
  return (ssize_t)len;
}

int own_sigaction(int sig, const struct sigaction* sa, struct sigaction* old) {
  if (g_keep_crash && sa && (sig == SIGSEGV || sig == SIGBUS || sig == SIGILL || sig == SIGFPE || sig == SIGABRT)) {
    ldr_log("kept our handler for signal %d", sig);
    sa = NULL;
  }
  return sigaction(sig, sa, old);
}

/* ---- threads: not imported by name, the program gets it with dlsym ---- */
struct start { void* (*fn)(void*); void* arg; };
static void* thread_start(void* p) {
  struct start s = *(struct start*)p;
  free(p);
  trace_thread_begin((void*)s.fn, s.arg);
  return s.fn(s.arg);
}
int own_pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*fn)(void*), void* arg) {
  if (g_trace) {
    size_t stack = 0;
    int det = 0;
    if (a) { pthread_attr_getstacksize(a, &stack); pthread_attr_getdetachstate(a, &det); }
    trace_args("pthread_create stack=%#zx detached=%d", stack, det);
  }
  struct start* s = malloc(sizeof *s);
  if (!s) return EAGAIN;
  s->fn = fn;
  s->arg = arg;
  int r = pthread_create(t, a, thread_start, s);
  if (r) free(s);
  return r;
}

/* ---- refused: there are no child processes on the PS5 ---- */
static int refuse(const char* what, const char* detail) {
  ldr_log("refused %s(%.80s)", what, detail ? detail : "");
  trace_args("refused %s \"%s\"", what, detail ? detail : "");
  errno = ENOSYS;
  return -1;
}
int own_fork(void) { return refuse("fork", NULL); }
int own_vfork(void) { return refuse("vfork", NULL); }
int own_execvp(const char* f, char* const a[]) { (void)a; return refuse("execvp", f); }
int own_execv(const char* f, char* const a[]) { (void)a; return refuse("execv", f); }
int own_execve(const char* f, char* const a[], char* const e[]) { (void)a; (void)e; return refuse("execve", f); }
FILE* own_popen(const char* c, const char* m) { (void)m; refuse("popen", c); return NULL; }
int own_pclose(FILE* f) { (void)f; return refuse("pclose", NULL); }
int own_system(const char* c) {
  if (!c) return 0; /* "is there a shell?" - no */
  return refuse("system", c);
}
