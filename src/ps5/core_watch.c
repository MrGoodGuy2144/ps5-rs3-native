// SPDX-License-Identifier: GPL-3.0-or-later
/* With RS3N_DEBUG=1: when no picture was shown for a while, writes down what every
 * thread of the program is doing. Each one is interrupted by a signal and notes its own
 * place and the likely callers, one after the other. */
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "disk.h"
#include "crash_regs.h"
#include "loader.h"
#include "net.h"
#include "trace.h"

enum { MOST = 256, DEPTH = 28, WORDS = 1200 };
static struct guest_thread* g_watched[MOST];
static pthread_mutex_t g_list = PTHREAD_MUTEX_INITIALIZER;
static struct { uint64_t rip, rsp, at[DEPTH]; int n; uint32_t ready; } g_note;
struct guest_thread* core_draw_thread;
void* core_gl_thread;
unsigned core_frames; /* counted by egl_show.c */
extern const char __rs3n_text_start[] __attribute__((weak)), __eh_frame_hdr_start[] __attribute__((weak));

/* The client's main thread limits the pictures per second where much is to be seen, mostly by waiting for memory. The
 * processor has two halves with a cache each: logical processors 0-7 and 8-15. Layouts to compare: 0 the system's own;
 * 1 main and drawing thread in the first half, the rest in the second; 2 the main thread alone in the first half. */
#ifdef __linux__
static void place(struct guest_thread* t) { (void)t; }
#else
int scePthreadGetaffinity(pthread_t, uint64_t*);
int scePthreadSetaffinity(pthread_t, uint64_t);
static uint64_t g_all;
static int g_layout;
static int place(struct guest_thread* t) {
  int first = t->number == 1 || (g_layout == 1 && t == core_draw_thread);
  return scePthreadSetaffinity((pthread_t)t->host_thread, !g_layout ? g_all : g_all & (first ? 0xff : 0xff00));
}
int core_layout(int layout) {
  int bad = 0;
  pthread_mutex_lock(&g_list);
  for (int i = 0; i < MOST && !g_all; ++i) if (g_watched[i] && scePthreadGetaffinity((pthread_t)g_watched[i]->host_thread, &g_all)) g_all = 0;
  if (!(g_all & 0xff) || !(g_all & 0xff00)) bad = -1;
  else {
    g_layout = layout;
    for (int i = 0; i < MOST; ++i) if (g_watched[i]) bad += !!place(g_watched[i]);
  }
  pthread_mutex_unlock(&g_list);
  return bad; /* threads that stayed where they were, or -1 */
}
#endif

void core_watch_add(struct guest_thread* t) {
  t->host_thread = (void*)pthread_self();
  pthread_mutex_lock(&g_list);
#ifndef __linux__
  if (g_layout)
#endif
    place(t);
  for (int i = 0; i < MOST; ++i) if (!g_watched[i]) { g_watched[i] = t; break; }
  pthread_mutex_unlock(&g_list);
}
/* Waits while the thread is being asked, so that it still exists then. */
void core_watch_remove(struct guest_thread* t) {
  pthread_mutex_lock(&g_list);
  for (int i = 0; i < MOST; ++i) if (g_watched[i] == t) g_watched[i] = NULL;
  pthread_mutex_unlock(&g_list);
}

static int is_own(uint64_t a) { return a >= (uint64_t)__rs3n_text_start && a < (uint64_t)__eh_frame_hdr_start; }
static void on_ask(int sig, siginfo_t* si, void* context) {
  (void)sig; (void)si;
  int saved = errno;
  slx_crash_regs r;
  slx_decode_ps5_ucontext(context, &r);
  g_note.rip = r.rip;
  g_note.rsp = r.rsp;
  g_note.n = 0;
  for (uint64_t at = r.rsp & ~7ull, v; at < (r.rsp & ~7ull) + 8 * WORDS && g_note.n < DEPTH; at += 8) {
    if (!core_read_word(at, &v)) break;
    if (is_own(v) || image_from_addr((void*)v)) g_note.at[g_note.n++] = v;
  }
  __atomic_store_n(&g_note.ready, 1, __ATOMIC_RELEASE);
  errno = saved;
}

static int put_place(char* b, size_t room, uint64_t a) {
  const image* im = image_from_addr((void*)a);
  return im ? snprintf(b, room, " %.12s+%#lx", im == &g_images[0] ? "rs" : im->name, (unsigned long)(a - (uint64_t)im->base))
            : is_own(a) ? snprintf(b, room, " app+%#lx", (unsigned long)(a - (uint64_t)__rs3n_text_start)) : snprintf(b, room, " %#lx", (unsigned long)a);
}
static void report(void) {
  core_log("==== no picture for a while; what the threads are doing:");
  for (int i = 0; i < MOST; ++i) {
    char b[1000];
    pthread_mutex_lock(&g_list);
    struct guest_thread* t = g_watched[i];
    if (!t || t->host_thread == (void*)pthread_self()) { pthread_mutex_unlock(&g_list); continue; }
    uint32_t calls = t->ring_at, last = calls ? t->ring[(calls - 1) & (CALL_RING - 1)].import : ~0u;
    int n = snprintf(b, sizeof b, "thread %d, %u calls, last %s:", t->number, calls, last < g_nslots ? g_slots[last].name : "none");
    g_note.ready = 0;
    int e = pthread_kill((pthread_t)t->host_thread, SIGINFO);
    for (int k = 0; !e && k < 200 && !__atomic_load_n(&g_note.ready, __ATOMIC_ACQUIRE); ++k) usleep(1000);
    int ready = __atomic_load_n(&g_note.ready, __ATOMIC_ACQUIRE);
    if (!ready) snprintf(b + n, sizeof b - (size_t)n, " no answer (error %d)", e);
    else {
      n += put_place(b + n, sizeof b - (size_t)n, g_note.rip);
      n += snprintf(b + n, sizeof b - (size_t)n, " |");
      for (int k = 0; k < g_note.n && n < (int)sizeof b - 60; ++k) n += put_place(b + n, sizeof b - (size_t)n, g_note.at[k]);
    }
    pthread_mutex_unlock(&g_list);
    core_log("%s", b);
    if (!ready) usleep(50000); /* a late answer must not land in the next note */
  }
  net_log_all();
  core_log("==== end");
}

#ifndef __linux__
int scePthreadSetprio(pthread_t thread, int priority); /* 256 is the highest, 700 normal */
#endif
/* ---- profile: with RS3N_PROFILE=1, where the drawing and the main thread are, 100 times a second each. One line per
 * sample in profile.txt: d or m (g: the graphics driver's second thread), then the place and its callers; a = app, r =
 * the client, others as they are.
 * tools/console/profile.py turns it into a table. */
static struct { uint64_t at[14]; int n; uint32_t ready; } g_sample;
static void on_sample(int sig, siginfo_t* si, void* context) {
  (void)sig; (void)si;
  int saved = errno, n = 0;
  slx_crash_regs r;
  uint64_t v, next;
  slx_decode_ps5_ucontext(context, &r);
  g_sample.at[n++] = r.rip;
  if (!is_own(r.rip) && !image_from_addr((void*)r.rip) && core_read_word(r.rsp, &v)) g_sample.at[n++] = v; /* a system call */
  for (uint64_t f = r.rbp; n < 14 && is_own(g_sample.at[n - 1]) && !(f & 7) && f > r.rsp && f - r.rsp < (8u << 20); f = next) {
    if (!core_read_word(f, &next) || !core_read_word(f + 8, &v)) break;
    g_sample.at[n++] = v;
    if (next <= f) break;
  }
  /* Inside the system: its callers on the stack, where old values may be among them. */
  if (n && !is_own(g_sample.at[n - 1]) && !image_from_addr((void*)g_sample.at[n - 1]))
    for (uint64_t at = r.rsp & ~7ull, end = at + 8 * 160; at < end && n < 10 && core_read_word(at, &v); at += 8) if (is_own(v)) g_sample.at[n++] = v;
  g_sample.n = n;
  __atomic_store_n(&g_sample.ready, 1, __ATOMIC_RELEASE);
  errno = saved;
}
static void sample(struct guest_thread* t, void* other, char kind) {
  char b[400];
  int e = 1, n = 0;
  pthread_mutex_lock(&g_list);
  g_sample.ready = 0;
  for (int i = 0; i < MOST; ++i) if (t && g_watched[i] == t) { e = pthread_kill((pthread_t)t->host_thread, SIGPROF); break; }
  if (other) e = pthread_kill((pthread_t)other, SIGPROF);
  for (int k = 0; !e && k < 400 && !__atomic_load_n(&g_sample.ready, __ATOMIC_ACQUIRE); ++k) usleep(50);
  if (!e && __atomic_load_n(&g_sample.ready, __ATOMIC_ACQUIRE)) {
    b[n++] = kind;
    for (int i = 0; i < g_sample.n; ++i) {
      uint64_t a = g_sample.at[i];
      const image* im = image_from_addr((void*)a);
      n += im == &g_images[0] ? snprintf(b + n, 24, " r%lx", (unsigned long)(a - (uint64_t)im->base)) : is_own(a) ? snprintf(b + n, 24, " a%lx", (unsigned long)(a - (uint64_t)__rs3n_text_start)) : snprintf(b + n, 24, " %lx", (unsigned long)a);
    }
    b[n++] = '\n';
    disk_log(DISK_PROFILE, b, (size_t)n);
  }
  pthread_mutex_unlock(&g_list);
}
static void* profile(void* unused) {
  (void)unused;
#ifndef __linux__
  scePthreadSetprio(pthread_self(), 300);
#endif
  for (;;) {
    struct guest_thread *draw = __atomic_load_n(&core_draw_thread, __ATOMIC_ACQUIRE), *first = NULL;
    for (int i = 0; i < 3; ++i) {
      usleep(2500);
      sample(NULL, __atomic_load_n(&core_gl_thread, __ATOMIC_ACQUIRE), 'g');
    }
    usleep(1200);
    sample(draw, NULL, 'd');
    usleep(1200);
    for (int i = 0; i < MOST && !first; ++i) { struct guest_thread* t = g_watched[i]; if (t && t->number == 1) first = t; }
    if (first != draw) sample(first, NULL, 'm');
  }
  return NULL;
}
static void* watch(void* unused) {
  unsigned before = 0, seconds = 0, reports = 0;
  (void)unused;
#ifndef __linux__
  if (scePthreadSetprio(pthread_self(), 300)) core_log("the watching thread keeps its priority"); /* must run when all processors are busy */
#endif
  for (;;) {
    sleep(10);
    seconds += 10;
    disk_report();
    unsigned now = __atomic_load_n(&core_frames, __ATOMIC_RELAXED);
    if (now - before < 10) {
      core_log("status after %u s: %u pictures in all, %u in the last 10 s", seconds, now, now - before);
      if (reports < 4) { ++reports; report(); }
    }
    before = now;
  }
  return NULL;
}
void core_watch_start(void) {
  pthread_t t;
  struct sigaction a;
  memset(&a, 0, sizeof a);
  a.sa_sigaction = on_ask;
  a.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
  if (sigaction(SIGINFO, &a, NULL)) core_log("no stall reports (error %d)", errno);
  else if (!pthread_create(&t, NULL, watch, NULL)) pthread_detach(t);
  const char* wish = core_getenv("RS3N_PROFILE");
  if (!wish || *wish != '1') return;
  a.sa_sigaction = on_sample;
  if (sigaction(SIGPROF, &a, NULL)) core_log("no profile (error %d)", errno);
  else if (!pthread_create(&t, NULL, profile, NULL)) pthread_detach(t);
}
