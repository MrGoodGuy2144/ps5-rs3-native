// SPDX-License-Identifier: GPL-3.0-or-later
/* Loads one Linux program and runs it on a thread of its own. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "core_internal.h"
#include "loader.h"
#include "threads.h"

extern _Noreturn void enter_program(void* entry, void* stack);
static struct { const char* path; int argc; char** argv; char** envp; const char* const* libs; int nlibs; } g_job;
static int g_how = -1, g_status;
const char* g_guest_path;

const char* core_program_path(void) { return g_guest_path; }

/* The first report of the current program counts. Threads end up parked, because
 * parts of the program may still run; the app itself goes on (next test) or closes. */
_Noreturn void core_program_ended(int how, int status) {
  int none = -1;
  g_status = status;
  __atomic_compare_exchange_n(&g_how, &none, how, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
  core_flush();
  for (;;) sleep(1000);
}

/* Linux's start layout: argc, argv, environment, auxiliary vector. */
enum { L_AT_NULL, L_AT_PHDR = 3, L_AT_PHENT, L_AT_PHNUM, L_AT_PAGESZ, L_AT_BASE, L_AT_FLAGS, L_AT_ENTRY, L_AT_UID = 11, L_AT_EUID, L_AT_GID, L_AT_EGID,
       L_AT_HWCAP = 16, L_AT_CLKTCK = 17, L_AT_SECURE = 23, L_AT_RANDOM = 25, L_AT_EXECFN = 31 };

/* The client's busiest glMapBufferRange: it always writes all of the range, so that the graphics driver need not wait
 * for its second thread there (driver/README.md, 0015). Found by its code; NULL: not found, then it waits. */
const void* core_full_write_call;
static const void* find_full_write_call(const image* im) {
  static const uint8_t code[] = {0x4c, 0x89, 0x44, 0x24, 0x18, 0x8b, 0x54, 0x24, 0x10, 0x4c, 0x89, 0xc6, 0x89, 0xef, 0xff, 0xd0}; /* ends with the call */
  const uint8_t* found = NULL;
  for (int i = 0; i < im->phnum; ++i) {
    if (im->phdr[i].p_type != PT_LOAD || !(im->phdr[i].p_flags & PF_X)) continue;
    const uint8_t *at = im->base + im->phdr[i].p_vaddr, *end = at + im->phdr[i].p_filesz;
    while ((at = memchr(at, code[0], (size_t)(end - at))) && (size_t)(end - at) >= sizeof code) {
      if (!memcmp(at, code, sizeof code)) {
        if (found) return NULL; /* not sure which one */
        found = at + sizeof code;
      }
      ++at;
    }
  }
  return found;
}

static void* run(void* unused) {
  (void)unused;
  static uint8_t random_bytes[16];
  if (guest_thread_enter_slow(0)) core_die("cannot set up the program's first thread");
  threads_program_starts();
  g_nimages = 0;
  memset(g_images, 0, sizeof g_images);
  g_guest_path = g_job.path;
  image_load(g_job.path);
  for (int i = 0; i < g_job.nlibs; ++i) image_load(g_job.libs[i]);
  for (int i = 0; i < g_nimages; ++i) image_relocate(&g_images[i]);
  core_full_write_call = find_full_write_call(&g_images[0]);
  for (int i = 0; i < g_nimages; ++i) image_protect(&g_images[i]);
  const image* im = &g_images[0];
  core_random(random_bytes, sizeof random_bytes);
  const uint64_t aux[][2] = {
      {L_AT_PHDR, (uint64_t)im->phdr}, {L_AT_PHENT, sizeof(Elf64_Phdr)}, {L_AT_PHNUM, (uint64_t)im->phnum}, {L_AT_PAGESZ, LDR_PAGE},
      {L_AT_BASE, 0}, {L_AT_FLAGS, 0}, {L_AT_ENTRY, (uint64_t)im->entry}, {L_AT_UID, 1000}, {L_AT_EUID, 1000}, {L_AT_GID, 1000}, {L_AT_EGID, 1000},
      {L_AT_CLKTCK, 100}, {L_AT_SECURE, 0}, {L_AT_RANDOM, (uint64_t)random_bytes}, {L_AT_EXECFN, (uint64_t)g_job.path}, {L_AT_NULL, 0}};
  int nenv = 0;
  while (g_job.envp[nenv]) ++nenv;
  size_t words = 1 + (size_t)g_job.argc + 1 + (size_t)nenv + 1 + sizeof aux / 8;
  uint64_t* sp = (uint64_t*)(((uintptr_t)__builtin_alloca(words * 8 + 16) + 15) & ~(uintptr_t)15);
  uint64_t* p = sp;
  *p++ = (uint64_t)g_job.argc;
  for (int i = 0; i < g_job.argc; ++i) *p++ = (uint64_t)g_job.argv[i];
  *p++ = 0;
  for (int i = 0; i < nenv; ++i) *p++ = (uint64_t)g_job.envp[i];
  *p++ = 0;
  memcpy(p, aux, sizeof aux);
  core_log_sync("starting %s with %d arguments", g_job.path, g_job.argc - 1); /* arguments themselves are not logged */
  enter_program(im->entry, sp);
}

int core_program_run(const char* path, int argc, char** argv, char** envp, const char* const* libs, int nlibs, int limit_s, int* status) {
  pthread_t t;
  pthread_attr_t a;
  g_job.path = path; g_job.argc = argc; g_job.argv = argv; g_job.envp = envp; g_job.libs = libs; g_job.nlibs = nlibs;
  __atomic_store_n(&g_how, -1, __ATOMIC_SEQ_CST);
  core_crash_handlers();
  core_exit_reset();
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, (size_t)8 << 20);
  pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  int e = pthread_create(&t, &a, run, NULL);
  pthread_attr_destroy(&a);
  if (e) { core_log_sync("cannot create the program's thread (error %d)", e); *status = 126; return ENDED_STOPPED; }
  for (long ms = 0; __atomic_load_n(&g_how, __ATOMIC_SEQ_CST) < 0; ms += 10) {
    usleep(10000);
    if (limit_s && ms > limit_s * 1000L) { core_log_sync("time limit of %d s reached", limit_s); *status = 124; return ENDED_STOPPED; }
  }
  *status = g_status;
  return g_how;
}
