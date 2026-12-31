// SPDX-License-Identifier: GPL-3.0-or-later
/* usage: rs3-loader [options] program [arguments...]
 *   --lib FILE        also load this image with our own loader (repeatable, dependencies first)
 *   --sdl FILE        SDL2 library to use for the program
 *   --trace DIR       count calls and log arguments to DIR/trace.tsv
 *   --argv0 NAME      argv[0] for the program
 *   --allow-unlisted  names missing in imports.def come from the PC's libc (tests)
 *   --keep-crash      the program may not install crash handlers (debugging) */
#define _GNU_SOURCE
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <ucontext.h>
#include <unistd.h>
#include "loader.h"

char** g_envp;
const char* g_guest_path;
int g_keep_crash;
extern _Noreturn void enter_program(void* entry, void* stack);

static void vlog(const char* fmt, va_list ap) {
  char b[1024];
  int n = snprintf(b, sizeof b, "[loader] ");
  n += vsnprintf(b + n, sizeof b - (size_t)n - 1, fmt, ap);
  if (n > (int)sizeof b - 2) n = (int)sizeof b - 2;
  b[n++] = '\n';
  if (write(2, b, (size_t)n) < 0) {}
}
void ldr_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); vlog(fmt, ap); va_end(ap); }
void ldr_die(const char* fmt, ...) {
  va_list ap; va_start(ap, fmt); vlog(fmt, ap); va_end(ap);
  trace_dump();
  _exit(126);
}

/* Until the program installs its own handlers (or for good with --keep-crash). */
static void on_crash(int sig, siginfo_t* si, void* ucv) {
  const ucontext_t* uc = ucv;
  uint8_t* pc = (uint8_t*)uc->uc_mcontext.gregs[REG_RIP];
  image* im = image_from_addr(pc);
  ldr_log("signal %d, address %p, pc %p = %s+%#lx", sig, si->si_addr, (void*)pc, im ? im->name : "host",
          im ? (unsigned long)(pc - im->base) : 0ul);
  const uint64_t* sp = (const uint64_t*)uc->uc_mcontext.gregs[REG_RSP];
  for (int i = 0, n = 0; i < 400 && n < 16; ++i) /* likely return addresses */
    if ((im = image_from_addr((void*)sp[i]))) { ldr_log("  stack+%d: %s+%#lx", i * 8, im->name, (unsigned long)(sp[i] - (uint64_t)im->base)); ++n; }
  trace_dump();
  signal(sig, SIG_DFL);
  raise(sig);
}

static void* build_stack(const image* im, int argc, char** argv, char** envp) {
  size_t size = 8u << 20;
  uint8_t* mem = mmap(NULL, size + LDR_PAGE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (mem == MAP_FAILED) ldr_die("no memory for the program's stack");
  mprotect(mem, LDR_PAGE, PROT_NONE);
  uint8_t* top = mem + size + LDR_PAGE - 64;
  if (getrandom(top, 16, 0) != 16) memset(top, 0x5a, 16);
  const uint64_t aux[][2] = {
      {AT_PHDR, (uint64_t)im->phdr}, {AT_PHENT, sizeof(Elf64_Phdr)}, {AT_PHNUM, (uint64_t)im->phnum},
      {AT_PAGESZ, getauxval(AT_PAGESZ)}, {AT_BASE, 0}, {AT_FLAGS, 0}, {AT_ENTRY, (uint64_t)im->entry},
      {AT_UID, getuid()}, {AT_EUID, geteuid()}, {AT_GID, getgid()}, {AT_EGID, getegid()}, {AT_SECURE, 0},
      {AT_CLKTCK, 100}, {AT_HWCAP, getauxval(AT_HWCAP)}, {AT_RANDOM, (uint64_t)top}, {AT_EXECFN, (uint64_t)g_guest_path},
      {AT_NULL, 0}};
  int nenv = 0;
  while (envp[nenv]) ++nenv;
  size_t words = 1 + (size_t)argc + 1 + (size_t)nenv + 1 + sizeof aux / 8;
  uint64_t* sp = (uint64_t*)(((uintptr_t)top - words * 8) & ~(uintptr_t)15);
  uint64_t* p = sp;
  *p++ = (uint64_t)argc;
  for (int i = 0; i < argc; ++i) *p++ = (uint64_t)argv[i];
  *p++ = 0;
  for (int i = 0; i < nenv; ++i) *p++ = (uint64_t)envp[i];
  *p++ = 0;
  memcpy(p, aux, sizeof aux);
  return sp;
}

int main(int argc, char** argv, char** envp) {
  const char *libs[MAX_IMAGES], *sdl = NULL, *trace = NULL, *argv0 = NULL;
  int nlibs = 0, i = 1;
  for (; i < argc && !strncmp(argv[i], "--", 2); ++i) {
    const char* o = argv[i];
    if (!strcmp(o, "--allow-unlisted")) g_allow_unlisted = 1;
    else if (!strcmp(o, "--keep-crash")) g_keep_crash = 1;
    else if (i + 1 == argc) ldr_die("%s needs a value", o);
    else if (!strcmp(o, "--lib") && nlibs < MAX_IMAGES - 1) libs[nlibs++] = argv[++i];
    else if (!strcmp(o, "--sdl")) sdl = argv[++i];
    else if (!strcmp(o, "--trace")) trace = argv[++i];
    else if (!strcmp(o, "--argv0")) argv0 = argv[++i];
    else ldr_die("unknown option %s", o);
  }
  if (i == argc) ldr_die("usage: rs3-loader [options] program [arguments...]");
  tls_check();

  static uint8_t altstack[65536];
  stack_t ss = {.ss_sp = altstack, .ss_size = sizeof altstack};
  sigaltstack(&ss, NULL);
  struct sigaction sa = {.sa_sigaction = on_crash, .sa_flags = SA_SIGINFO | SA_ONSTACK};
  int sigs[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};
  for (size_t k = 0; k < sizeof sigs / sizeof *sigs; ++k) sigaction(sigs[k], &sa, NULL);

  char* full = realpath(argv[i], NULL);
  if (!full) ldr_die("cannot find %s", argv[i]);
  g_guest_path = full;
  g_envp = envp;
  image_load(full);
  for (int k = 0; k < nlibs; ++k) image_load(libs[k]);
  if (trace) trace_init(trace);
  imports_open_libs(sdl);
  for (int k = 0; k < g_nimages; ++k) image_relocate(&g_images[k]);
  for (int k = 0; k < g_nimages; ++k) image_redirect_fs(&g_images[k]);
  for (int k = 0; k < g_nimages; ++k) image_protect(&g_images[k]);
  if (argv0) argv[i] = (char*)argv0;
  void* sp = build_stack(&g_images[0], argc - i, argv + i, envp);
  guest_thread_enter();
  ldr_log("starting %s", full);
  enter_program(g_images[0].entry, sp);
}
