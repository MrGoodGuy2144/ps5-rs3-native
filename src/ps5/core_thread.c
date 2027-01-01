// SPDX-License-Identifier: GPL-3.0-or-later
/* Moves the %fs base of a thread into a block of our own and back. */
#include <pthread.h>
#include <stdlib.h>
#include <machine/sysarch.h>
#include "core_internal.h"
#include "core_layout.h"
#include "files.h"
#include "loader.h"
#include "threads.h"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static void* g_free[64]; /* blocks of ended threads, for reuse */
static int g_nfree, g_number;
static pthread_key_t g_key;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void system_thread_ends(void* unused) { (void)unused; guest_thread_leave(); }
static void make_key(void) { pthread_key_create(&g_key, system_thread_ends); }

int guest_thread_enter_slow(int system_thread) {
  if (guest_thread_entered()) return 0;
  uint64_t base = 0;
  if (sysarch(AMD64_GET_FSBASE, &base) || !base) core_die("cannot read the %%fs base (error %d)", errno);
  pthread_mutex_lock(&g_lock);
  void* block = g_nfree ? g_free[--g_nfree] : NULL;
  int number = ++g_number;
  pthread_mutex_unlock(&g_lock);
  if (!block && posix_memalign(&block, 64, GUEST_BLOCK_BYTES)) {
    core_log_sync("no memory for a thread block (thread %d)", number);
    return -1;
  }
  struct guest_thread* t = guest_block_prepare(block, (void*)base, number);
  t->system_thread = system_thread != 0;
  if (system_thread) { /* nobody will call leave for it: the key's destructor does */
    pthread_once(&g_once, make_key);
    pthread_setspecific(g_key, t);
  }
  uint64_t to = (uint64_t)t;
  if (sysarch(AMD64_SET_FSBASE, &to)) core_die("cannot move the %%fs base (error %d)", errno);
  core_watch_add(t);
  return 0;
}

void guest_thread_leave(void) {
  if (!guest_thread_entered()) return;
  struct guest_thread* t = guest_self();
  core_run_thread_exit(t);
  core_watch_remove(t);
  threads_thread_ends(); /* pthread keys */
  files_thread_end();
  egl_thread_ends();
  core_heap_thread_done();
  if (t->system_thread) pthread_setspecific(g_key, NULL);
  uint64_t base = t->host_base;
  t->magic = 0;
  if (sysarch(AMD64_SET_FSBASE, &base)) core_die("cannot move the %%fs base back (error %d)", errno);
  pthread_mutex_lock(&g_lock);
  void* block = t->block;
  if (g_nfree < 64) { g_free[g_nfree++] = block; block = NULL; }
  pthread_mutex_unlock(&g_lock);
  free(block);
}

/* The shared loader's checks. The program's block is ours, any size up to 0xfca0 fits. */
void tls_check(void) {}
void tls_check_image(const image* im) {
  for (int i = 0; i < im->phnum; ++i) {
    const Elf64_Phdr* p = &im->phdr[i];
    if (p->p_type != PT_TLS || !p->p_memsz) continue;
    if (im != &g_images[0]) ldr_die("%s has its own TLS segment; only the program may have one", im->name);
    if (p->p_filesz) ldr_die("%s: TLS has initialised bytes; only zero-filled TLS is supported", im->name);
    if (p->p_align > 32 || ((p->p_memsz + p->p_align - 1) & ~(p->p_align - 1)) > GUEST_TLS_BYTES)
      ldr_die("%s: TLS size %#lx align %#lx does not fit", im->name, (unsigned long)p->p_memsz, (unsigned long)p->p_align);
  }
}
