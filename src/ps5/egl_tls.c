// SPDX-License-Identifier: GPL-3.0-or-later
/* Thread-local variables (-femulated-tls), for the OpenGL driver and for our own code: what the compiler calls for each
 * access. The version in the compiler's library is built for another system, where pthread_once_t has 4 instead of 16
 * bytes, so it must not be linked in. From ps5-openwheels (title_compat.cpp), based on syobon-action-ps5's stand-ins,
 * Copyright (C) 2026 Andrei Kvapil; new: every OpenGL call reads such variables several times, so threads of the
 * program find their block directly in their struct guest_thread. */
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include "core_internal.h"

#ifdef __linux__ /* tests/egl/tls_test.c */
#define ENTERED() (SELF()->magic == GUEST_MAGIC)
#else
#define ENTERED() guest_thread_entered()
#endif

struct variable { size_t size, align; uintptr_t index; /* 0: not used yet */ const void* initial; };
struct at_exit { void (*call)(void*); void* object; struct at_exit* next; };
struct block { struct at_exit* exits; /* the newest first */ size_t count; void* slots[]; };

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static pthread_key_t g_key;
static uintptr_t g_count;

static void set_block(struct block* b) {
  pthread_setspecific(g_key, b);
  if (ENTERED()) SELF()->tls_block = b;
}
static void free_block(void* p) {
  struct block* b = p;
  set_block(b); /* the destructors may still use the variables, and even make new ones */
  for (struct at_exit* e; (e = b->exits); b = pthread_getspecific(g_key)) {
    b->exits = e->next;
    e->call(e->object);
    free(e);
  }
  set_block(NULL);
  for (size_t i = 0; i < b->count; ++i) free(b->slots[i]);
  free(b);
}
static void make_key(void) { pthread_key_create(&g_key, free_block); }

/* This thread's block with room for variable number `index`. */
static struct block* block_for(uintptr_t index) {
  pthread_once(&g_once, make_key);
  struct block* b = pthread_getspecific(g_key);
  if (!b || b->count < index) {
    size_t old = b ? b->count : 0, count = index + 32;
    b = realloc(b, sizeof *b + count * sizeof *b->slots);
    if (!b) core_die("no memory for thread variables");
    if (!old) b->exits = NULL;
    memset(b->slots + old, 0, (count - old) * sizeof *b->slots);
    b->count = count;
  }
  set_block(b);
  return b;
}

/* The C++ library hands over the destructors of thread_local objects here. */
int __cxa_thread_atexit_impl(void (*call)(void*), void* object, void* dso) {
  (void)dso;
  struct at_exit* e = malloc(sizeof *e);
  if (!e) return -1;
  struct block* b = block_for(1);
  *e = (struct at_exit){call, object, b->exits};
  b->exits = e;
  return 0;
}

static __attribute__((noinline)) void* slow(struct variable* v) {
  uintptr_t index = __atomic_load_n(&v->index, __ATOMIC_ACQUIRE);
  if (!index) {
    pthread_mutex_lock(&g_lock);
    index = v->index;
    if (!index) { index = ++g_count; __atomic_store_n(&v->index, index, __ATOMIC_RELEASE); }
    pthread_mutex_unlock(&g_lock);
  }
  void** slot = &block_for(index)->slots[index - 1];
  if (!*slot) {
    if (posix_memalign(slot, v->align < sizeof(void*) ? sizeof(void*) : v->align, v->size)) core_die("no memory for a thread variable");
    if (v->initial) memcpy(*slot, v->initial, v->size); else memset(*slot, 0, v->size);
  }
  return *slot;
}

void* __emutls_get_address(struct variable* v) {
  if (__builtin_expect(ENTERED(), 1)) {
    const struct block* b = SELF()->tls_block;
    uintptr_t index = __atomic_load_n(&v->index, __ATOMIC_ACQUIRE);
    if (__builtin_expect(b && index && index <= b->count && b->slots[index - 1], 1)) return b->slots[index - 1];
  }
  return slow(v);
}
