// SPDX-License-Identifier: GPL-3.0-or-later
/* Trace results: counters from hook.c plus a set of distinct argument lines.
 * A helper thread rewrites <dir>/trace.tsv every few seconds, so a killed or
 * crashed run still leaves its results. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/syscall.h>
#include "trace.h"

int g_trace;
extern char ldr_stubs[];
extern uint32_t trace_thread_fresh(void);
static char g_dir[400];
static uint64_t g_tsc0;
static struct timespec g_ts0;

#define MAX_LINES 16384
static struct line { char* text; uint32_t hash, count, order; uint16_t thread; uint64_t tsc; long long min, max; int ranged; } g_lines[MAX_LINES];
static uint32_t g_nlines, g_dropped;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

void* slot_new(const char* name, const char* from, void* target, int kind) {
  uint32_t i = __atomic_fetch_add(&g_nslots, 1, __ATOMIC_RELAXED);
  if (i >= MAX_SLOTS) ldr_die("more than %d import stubs", MAX_SLOTS);
  g_slots[i].name = name;
  g_slots[i].from = from;
  g_slots[i].kind = kind;
  g_slots[i].target = target;
  return ldr_stubs + 16 * (size_t)i;
}

static void where(char* out, size_t n, void* p) {
  image* im = image_from_addr(p);
  if (im) snprintf(out, n, "%s+%#lx", im->name, (unsigned long)((uint8_t*)p - im->base));
  else snprintf(out, n, p ? "host" : "-");
}

void slot_missing(const slot* s, void* caller) {
  char w[128];
  where(w, sizeof w, caller);
  ldr_die("import without an implementation was called: %s (from %s)", s->name, w);
}

/* The key text identifies the line; repeats only raise its count. */
static void add_line(int ranged, long long v, const char* fmt, va_list ap) {
  if (!g_trace) return;
  int e = errno;
  char buf[600];
  vsnprintf(buf, sizeof buf, fmt, ap);
  uint32_t h = 2166136261u;
  for (char* p = buf; *p; ++p) {
    if ((unsigned char)*p < 32) *p = ' ';
    h = (h ^ (unsigned char)*p) * 16777619u;
  }
  /* A crash handler may interrupt us here: give up rather than wait for ever. */
  int got = 0;
  for (int i = 0; i < 2000 && !(got = !pthread_mutex_trylock(&g_lock)); ++i) sched_yield();
  if (got) {
    uint32_t i = h % MAX_LINES, n = 0;
    while (n < MAX_LINES && g_lines[i].text && (g_lines[i].hash != h || strcmp(g_lines[i].text, buf))) { i = (i + 1) % MAX_LINES; ++n; }
    struct line* l = &g_lines[i];
    if (!l->text && g_nlines < MAX_LINES * 3 / 4) {
      l->text = strdup(buf); l->hash = h; l->order = ++g_nlines; l->tsc = rdtsc();
      l->thread = (uint16_t)trace_thread_id(); l->ranged = ranged; l->min = l->max = v;
    }
    if (n < MAX_LINES && l->text) { ++l->count; if (v < l->min) l->min = v; if (v > l->max) l->max = v; }
    else ++g_dropped;
    pthread_mutex_unlock(&g_lock);
  }
  errno = e;
}
void trace_args(const char* fmt, ...) { va_list ap; va_start(ap, fmt); add_line(0, 0, fmt, ap); va_end(ap); }
void trace_args_range(long long v, const char* fmt, ...) { va_list ap; va_start(ap, fmt); add_line(1, v, fmt, ap); va_end(ap); }

static const char* const kinds[] = {"pass", "own", "refuse", "data", "optional"};

void trace_dump(void) {
  if (!g_trace) return;
  static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
  if (pthread_mutex_trylock(&one)) return;
  struct timespec now;
  clock_gettime(CLOCK_MONOTONIC, &now);
  uint64_t t = rdtsc() - g_tsc0;
  double ns = (double)(now.tv_sec - g_ts0.tv_sec) * 1e9 + (double)(now.tv_nsec - g_ts0.tv_nsec);
  double sec = ns > 0 && t ? ns / (double)t / 1e9 : 0; /* seconds per tick */
#define T(x) ((double)((x) - g_tsc0) * sec)
  char tmp[460], out[460], w[128], w2[128];
  snprintf(tmp, sizeof tmp, "%s/trace.tmp", g_dir);
  snprintf(out, sizeof out, "%s/trace.tsv", g_dir);
  FILE* f = fopen(tmp, "we");
  if (!f) { pthread_mutex_unlock(&one); return; }
  uint32_t nt = g_nthreads < MAX_THREADS ? g_nthreads : MAX_THREADS, ns_ = g_nslots;
  fprintf(f, "runtime\t%.3f\tthreads\t%u\tdropped\t%u\n", ns / 1e9, g_nthreads, g_dropped);
  for (uint32_t i = 0; i < nt; ++i) {
    where(w, sizeof w, g_threads[i].start);
    where(w2, sizeof w2, g_threads[i].object);
    fprintf(f, "thread\t%u\t%.3f\t%s\t%s\t%d\n", i, T(g_threads[i].tsc), w, w2, g_threads[i].tid);
  }
  for (uint32_t i = 0; i < ns_; ++i) {
    const slot* s = &g_slots[i];
    uint64_t total = 0;
    for (uint32_t k = 0; k < nt; ++k) total += g_counts[k][i];
    where(w2, sizeof w2, s->first_caller);
    fprintf(f, "import\t%s\t%s\t%s\t%lu\t%u\t%.4f\t%u\t%s\t", s->name, s->from, kinds[s->kind], (unsigned long)total,
            s->order, s->order ? T(s->first_tsc) : 0.0, s->first_thread, w2);
    for (uint32_t k = 0; k < nt; ++k) if (g_counts[k][i]) fprintf(f, "%u:%u,", k, g_counts[k][i]);
    fputc('\n', f);
  }
  pthread_mutex_lock(&g_lock);
  for (uint32_t i = 0; i < MAX_LINES; ++i) if (g_lines[i].text) {
    const struct line* l = &g_lines[i];
    fprintf(f, "arg\t%u\t%.4f\t%u\t%u\t%s", l->order, T(l->tsc), l->thread, l->count, l->text);
    if (l->ranged) fprintf(f, " [%lld..%lld]", l->min, l->max);
    fputc('\n', f);
  }
  pthread_mutex_unlock(&g_lock);
  if (!fclose(f)) rename(tmp, out);
  pthread_mutex_unlock(&one);
}

static void* writer(void* a) {
  (void)a;
  for (int i = 0;; ++i) { usleep(i < 20 ? 250000 : 3000000); trace_dump(); }
  return NULL;
}

/* rs2client starts threads through its own wrapper, which passes {function, argument}.
 * `object` is the vtable of a std::thread state and tells the threads apart. */
void trace_thread_begin(void* start, void* arg) {
  if (!g_trace) return;
  uint32_t id = trace_thread_fresh();
  uint8_t* wrap = strncmp(g_images[0].name, "rs2client", 9) ? NULL : image_export("pthread_create", NULL, NULL, NULL);
  if (wrap && (uint8_t*)start >= wrap && (uint8_t*)start < wrap + 0x400) {
    start = ((void**)arg)[0];
    arg = ((void**)arg)[1];
    if (arg && image_from_addr(*(void**)arg)) g_threads[id].object = *(void**)arg;
  }
  g_threads[id].start = start;
  g_threads[id].tid = (int)syscall(SYS_gettid);
}

void trace_init(const char* dir) {
  snprintf(g_dir, sizeof g_dir, "%s", dir);
  g_trace = 1;
  g_tsc0 = rdtsc();
  clock_gettime(CLOCK_MONOTONIC, &g_ts0);
  trace_thread_begin(NULL, NULL);
  sigset_t all, old;
  sigfillset(&all);
  pthread_sigmask(SIG_SETMASK, &all, &old);
  pthread_t t;
  if (!pthread_create(&t, NULL, writer, NULL)) pthread_detach(t);
  pthread_sigmask(SIG_SETMASK, &old, NULL);
}
