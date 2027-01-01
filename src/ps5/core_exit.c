// SPDX-License-Identifier: GPL-3.0-or-later
/* exit, atexit and C++ destructors of the program. */
#include <pthread.h>
#include <stdlib.h>
#include "core_internal.h"
#include "disk.h"
#include "files.h"
#include "loader.h"

struct handler { struct handler* next; void (*fn)(void*); void* arg; void* dso; };
static struct handler* g_list; /* newest first */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

int ps5___cxa_atexit(void (*fn)(void*), void* arg, void* dso) {
  struct handler* h = malloc(sizeof *h);
  if (!h) return -1;
  h->fn = fn;
  h->arg = arg;
  h->dso = dso;
  pthread_mutex_lock(&g_lock);
  h->next = g_list;
  g_list = h;
  pthread_mutex_unlock(&g_lock);
  return 0;
}

/* Runs the handlers of one image, or all of them for NULL. They may add new ones. */
void ps5___cxa_finalize(void* dso) {
  for (;;) {
    pthread_mutex_lock(&g_lock);
    struct handler** p = &g_list;
    while (*p && dso && (*p)->dso != dso) p = &(*p)->next;
    struct handler* h = *p;
    if (h) *p = h->next;
    pthread_mutex_unlock(&g_lock);
    if (!h) return;
    void (*fn)(void*) = h->fn;
    void* arg = h->arg;
    free(h);
    fn(arg);
  }
}

int ps5___cxa_thread_atexit_impl(void (*fn)(void*), void* arg, void* dso) {
  struct handler* h = malloc(sizeof *h);
  if (!h) return -1;
  h->fn = fn;
  h->arg = arg;
  h->dso = dso;
  h->next = guest_self()->exit_list;
  guest_self()->exit_list = h;
  return 0;
}
void core_run_thread_exit(struct guest_thread* t) {
  for (struct handler* h; (h = t->exit_list);) {
    t->exit_list = h->next;
    void (*fn)(void*) = h->fn;
    void* arg = h->arg;
    free(h);
    fn(arg);
  }
}

/* A program that crashed never ran its handlers; they must not run in the next one. */
void core_exit_reset(void) {
  pthread_mutex_lock(&g_lock);
  g_list = NULL;
  pthread_mutex_unlock(&g_lock);
  files_reset();
}

/* No fork here, so its handlers never run. */
int ps5___register_atfork(void (*a)(void), void (*b)(void), void (*c)(void), void* dso) { (void)a; (void)b; (void)c; (void)dso; return 0; }

void core_run_exit_handlers(void) {
  core_run_thread_exit(guest_self()); /* of the thread that calls exit, as on Linux */
  ps5___cxa_finalize(NULL);
  for (int i = 0; i < g_nimages; ++i) image_run_fini(&g_images[i]);
  files_flush_all(); /* what printf and fwrite still hold */
  disk_finish(5);
}

_Noreturn void ps5_exit(int status) {
  static int once;
  if (__atomic_exchange_n(&once, 1, __ATOMIC_SEQ_CST)) core_program_ended(ENDED_NORMAL, status & 255);
  core_log("the program calls exit(%d)", status);
  core_run_exit_handlers();
  once = 0; /* for the next test program */
  core_program_ended(ENDED_NORMAL, status & 255);
}
_Noreturn void ps5_abort(void) {
  void* ra = __builtin_return_address(0);
  const image* im = image_from_addr(ra);
  core_die("the program called abort() from %s+%#lx", im ? im->name : "?", im ? (unsigned long)((uint8_t*)ra - im->base) : 0ul);
}
_Noreturn void ps5___stack_chk_fail(void) {
  void* ra = __builtin_return_address(0);
  const image* im = image_from_addr(ra);
  core_die("stack smashing detected in %s+%#lx", im ? im->name : "?", im ? (unsigned long)((uint8_t*)ra - im->base) : 0ul);
}

int ps5___libc_start_main(int (*main_fn)(int, char**, char**), int argc, char** argv, int (*init)(int, char**, char**),
                          void (*fini)(void), void (*rtld_fini)(void), void* stack_end) {
  (void)rtld_fini; (void)stack_end;
  char** envp = argv + argc + 1;
  for (int i = 1; i < g_nimages; ++i) image_run_init(&g_images[i], argc, argv, envp);
  if (init) { /* programs linked before glibc 2.34 bring their own init/fini */
    if (fini) ps5___cxa_atexit((void (*)(void*))(void*)fini, NULL, NULL);
    init(argc, argv, envp);
  } else image_run_init(&g_images[0], argc, argv, envp);
  ps5_exit(main_fn(argc, argv, envp));
}
