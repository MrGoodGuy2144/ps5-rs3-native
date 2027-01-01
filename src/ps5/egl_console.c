// SPDX-License-Identifier: GPL-3.0-or-later
/* The console's side of the EGL layer, and what the OpenGL driver (ps5-opengl) gets instead of the C library:
 * driver/build.sh renames these calls in the driver to gldrv_*. */
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ps5_opengl_display_modes.h>
#include "core.h"
#include "core_internal.h"
#include "disk.h"
#include "egl_local.h"
#include "sce.h"

/* ---- the platform for egl.c and egl_show.c ---- */
const EGLint egl_host_attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};

void egl_host_mode(EGLDisplay d, int width, int height, int hz) {
  mkdir(GUEST_DIR "/shader-cache", 0777);
  if (!eglSetDisplayModePS5(d, width, height)) core_log("EGL: screen size %dx%d refused, error 0x%04x", width, height, (unsigned)eglGetError());
  if (!eglSetDisplayRefreshPS5(d, hz)) core_log("EGL: %d Hz refused, error 0x%04x", hz, (unsigned)eglGetError());
}
EGLSurface egl_host_screen(EGLDisplay d, EGLConfig c, int width, int height) {
  (void)width; (void)height; /* set with the mode */
  return eglCreateWindowSurface(d, c, 0, NULL);
}
int egl_host_hz(EGLDisplay d) {
  /* Asked once, when the screen is opened: the driver's lock must not be taken on its second thread. */
  static int known;
  EGLint w = 0, h = 0, hz = 0;
  if (!known && eglGetDisplayModePS5(d, &w, &h, &hz)) known = hz;
  return known;
}

/* Mesa has an entry for every OpenGL name it ever heard of; those that this kind of context lacks only report an error.
 * They are the ones where the thread's function table still has the "no operation" entry. */
int _mesa_glapi_get_proc_offset(const char* name);
void* const* _mesa_glapi_get_dispatch(void);
void* const* _glapi_new_nop_table(void);
static void* const* g_nothing;
static void make_nothing(void) { g_nothing = _glapi_new_nop_table(); }
int egl_host_has_gl(const char* name) {
  static pthread_once_t once = PTHREAD_ONCE_INIT;
  pthread_once(&once, make_nothing);
  int at = _mesa_glapi_get_proc_offset(name);
  if (at < 0) return 0;
  if (eglGetCurrentContext() == EGL_NO_CONTEXT || !g_nothing) return 1; /* cannot tell */
  return _mesa_glapi_get_dispatch()[at] != g_nothing[at];
}

/* The driver has looked for its switches before env.txt was read. */
void ps5_opengl_read_settings(void);
void ps5_opengl_full_write_call(const void* return_address);
extern uint64_t ps5_gl_thread_counts[4]; /* of the second thread: maps without and with waiting, fences, framebuffer checks */
extern const void* core_full_write_call;
void egl_host_settings(void) {
  ps5_opengl_read_settings();
  ps5_opengl_full_write_call(core_full_write_call);
  const char* threaded = core_getenv("PS5_GLTHREAD");
  if (threaded) core_log("EGL: second driver thread %.4s, the program's busiest map %s", threaded, core_full_write_call ? "found" : "not found");
  const char *fast = core_getenv("PS5GL_FAST"), *trace = core_getenv("PS5GL_TRACE");
  if (fast || trace) core_log("EGL: driver switches: fast %.20s, trace %.20s", fast ? fast : "as built", trace ? trace : "off");
}
/* One file per shader, in one write. */
void egl_host_save_shader(unsigned program, unsigned type, const char* text, size_t size) {
  char p[100];
  mkdir(GUEST_DIR "/shaders", 0777);
  snprintf(p, sizeof p, GUEST_DIR "/shaders/%u-%s.glsl", program, type == 0x8B31 ? "vertex" : type == 0x8B30 ? "fragment" : type == 0x8DD9 ? "geometry" : type == 0x91B9 ? "compute" : "tessellation");
  int f = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (f < 0) return;
  if (write(f, text, size) != (ssize_t)size) CORE_LOG_ONCE("a shader could not be saved");
  close(f);
}
/* As in ps5_fast.h of the driver. */
enum { SECTIONS = 12 };
struct ps5_opengl_times { uint64_t cycles[SECTIONS], calls[SECTIONS], reused_state, full_state; };
void ps5_opengl_times(struct ps5_opengl_times* out, int on);
extern uint64_t ps5_batch_counts[8]; /* in batches, then why not */
uint64_t sceKernelGetTscFrequency(void);
void egl_host_times(int frames) {
  static const char* const name[SECTIONS] = {"draw call", "lock", "descriptors", "checks", "bindings", "state", "commands", "submit", "retire", "CPU access", "upload", "new resource"};
  struct ps5_opengl_times t;
  char b[700];
  int n = 0;
  ps5_opengl_times(&t, 1);
  uint64_t c[8];
  for (int i = 0; i < 8; ++i) c[i] = __atomic_exchange_n(&ps5_batch_counts[i], 0, __ATOMIC_RELAXED);
  if (!frames) return;
  for (int i = 0; i < SECTIONS; ++i) n += snprintf(b + n, sizeof b - (size_t)n, "%s%s %.0fx %.2f ms", i ? ", " : "", name[i], (double)t.calls[i] / frames, (double)t.cycles[i] * 1e3 / (double)sceKernelGetTscFrequency() / frames);
  core_log("driver, per frame: %s; state reused %.0f, new %.0f", b, (double)t.reused_state / frames, (double)t.full_state / frames);
  static const char* const why[8] = {"batched", "input", "shader", "query", "framebuffer", "depth", "vertex", "texture"};
  n = 0;
  for (int i = 0; i < 8; ++i) n += snprintf(b + n, sizeof b - (size_t)n, "%s%s %.1f", i ? ", " : "", why[i], (double)c[i] / frames);
  core_log("draws per frame, and why some are not batched: %s", b);
  uint64_t m[4];
  for (int i = 0; i < 4; ++i) m[i] = __atomic_exchange_n(&ps5_gl_thread_counts[i], 0, __ATOMIC_RELAXED);
  if (m[0] | m[1] | m[2] | m[3]) core_log("second driver thread, per frame: %.1f maps without waiting, %.1f with, %.1f fences, %.1f framebuffer checks", (double)m[0] / frames, (double)m[1] / frames, (double)m[2] / frames, (double)m[3] / frames);
}
/* ---- the driver's second thread: RS3N_TRY=1 gives it another place or priority every 10 s, to compare them in one run (2: the client's threads).
 * The processor has two halves with a cache each: logical processors 0-7 and 8-15. ---- */
void* ps5_opengl_worker(void);
int scePthreadGetaffinity(pthread_t, uint64_t*);
int scePthreadSetaffinity(pthread_t, uint64_t);
int scePthreadGetprio(pthread_t, int*);
int scePthreadSetprio(pthread_t, int);
void egl_host_gl_thread(void) {
  if (!core_debug()) return;
  __atomic_store_n(&core_draw_thread, guest_self(), __ATOMIC_RELEASE);
  __atomic_store_n(&core_gl_thread, ps5_opengl_worker(), __ATOMIC_RELEASE);
}
extern bool ps5_opengl_plain_context;
bool ps5_opengl_run_later(void (*run)(void*), void* data);
bool ps5_opengl_borrow(EGLSurface draw, EGLSurface read, EGLContext x);
bool ps5_opengl_swap_borrowed(int interval);
bool ps5_opengl_give_back(void);
int egl_host_later(void (*run)(void*), void* data) {
  static int wish = -1; /* PS5_GLTHREAD_SHOW=0: the program's thread shows the pictures, as before */
  if (wish < 0) { const char* w = core_getenv("PS5_GLTHREAD_SHOW"); wish = !w || *w != '0'; }
  int ok = wish && ps5_opengl_run_later(run, data);
  static int told = -1;
  if (told != ok) { told = ok; core_log("EGL: pictures are shown by the %s", ok ? "driver's second thread" : "program's thread"); }
  return ok;
}
int egl_host_borrow(EGLSurface draw, EGLSurface read, EGLContext x) { return ps5_opengl_borrow(draw, read, x); }
int egl_host_show(int interval) { return ps5_opengl_swap_borrowed(interval); }
int egl_host_give_back(void) { return ps5_opengl_give_back(); }
EGLContext egl_host_plain_context(EGLDisplay d, EGLConfig c, const EGLint* attributes) {
  ps5_opengl_plain_context = true; /* contexts of the program made just now would only lose speed */
  EGLContext x = eglCreateContext(d, c, EGL_NO_CONTEXT, attributes);
  ps5_opengl_plain_context = false;
  return x;
}
void egl_host_try(void) {
  static const char* const name[4] = {"as the system does it", "first half", "second half", "as the system does it, high priority"};
  static uint64_t all;
  static int usual, step;
  const char* wish = core_getenv("RS3N_TRY");
  pthread_t t = (pthread_t)core_gl_thread;
  if (!t) return;
  if (!all) {
    int a = scePthreadGetaffinity(t, &all), b = scePthreadGetprio(t, &usual);
    core_log("try: the second thread may use processors %#lx, priority %d (results %#x %#x)", (unsigned long)all, usual, (unsigned)a, (unsigned)b);
    if (a || b || !all) { all = 0; return; }
  }
  if (wish && *wish == '2') { /* where the client's threads run, another layout every 10 s */
    static const char* const layout[3] = {"as the system does it", "main and drawing in the first half", "main alone in the first half"};
    static int at;
    at = (at + 1) % 3;
    int bad = core_layout(at);
    core_log("try: next 10 s: layout %d, %s (%d threads refused)", at, layout[at], bad);
  }
  if (!wish || *wish != '1') { /* the second half was 3 % faster */
    static pthread_t placed;
    if (placed != t && (all & 0xff00)) { placed = t; core_log("the driver's second thread: second half of the processor, result %#x", (unsigned)scePthreadSetaffinity(t, all & 0xff00)); }
    return;
  }
  step = (step + 1) % 4;
  uint64_t mask = step == 1 ? all & 0xff : step == 2 ? all & 0xff00 : all;
  int a = mask ? scePthreadSetaffinity(t, mask) : -1, b = scePthreadSetprio(t, step == 3 ? 400 : usual);
  core_log("try: next 10 s: %s (results %#x %#x)", name[step], (unsigned)a, (unsigned)b);
}
void egl_host_memory(void) {
  size_t ours, driver, all;
  core_direct_numbers(&ours, &driver, &all);
  core_log("direct memory: %zu MB program and app, %zu MB graphics driver, %zu MB in all", ours >> 20, driver >> 20, all >> 20);
}

/* ---- memory of the driver: from the program's heap, which is large and has no fixed size. The C library's own
 * functions (strdup, asprintf) still use the console's heap, so freeing looks where a block came from. ---- */
void* gldrv_malloc(size_t n) { return ps5_malloc(n); }
void* gldrv_calloc(size_t n, size_t size) { return ps5_calloc(n, size); }
void gldrv_free(void* p) { if (core_heap_owns(p)) ps5_free(p); else free(p); }
size_t gldrv_malloc_usable_size(void* p) { return core_heap_owns(p) ? ps5_malloc_usable_size(p) : 0; }
void* gldrv_realloc(void* p, size_t n) { return !p || core_heap_owns(p) ? ps5_realloc(p, n) : realloc(p, n); }
int gldrv_posix_memalign(void** out, size_t align, size_t n) { void* p = ps5_memalign(align, n); if (!p) return ENOMEM; *out = p; return 0; }
void* gldrv_new(size_t n) {
  void* p = ps5_malloc(n ? n : 1);
  if (!p) core_die("no memory for the graphics driver (%zu bytes)", n);
  return p;
}
void* gldrv_new_nothrow(size_t n, const void* unused) { (void)unused; return ps5_malloc(n ? n : 1); }
void gldrv_delete(void* p) { gldrv_free(p); }
void gldrv_delete_sized(void* p, size_t n) { (void)n; gldrv_free(p); }

/* Textures, buffers and pictures. */
int32_t gldrv_sceKernelAllocateDirectMemory(int64_t start, int64_t end, size_t size, size_t align, int type, int64_t* physical) {
  if (core_direct_driver((int64_t)size)) {
    CORE_LOG_ONCE("graphics driver: over its memory limit with another %zu KB", size >> 10);
    return (int32_t)0x8002000c; /* out of memory */
  }
  int32_t e = sceKernelAllocateDirectMemory(start, end, size, align, type, physical);
  if (e) { core_direct_driver(-(int64_t)size); CORE_LOG_ONCE("graphics driver: no direct memory for %zu KB, error %#x", size >> 10, (unsigned)e); }
  return e;
}
int32_t gldrv_sceKernelReleaseDirectMemory(int64_t start, size_t size) {
  int32_t e = sceKernelReleaseDirectMemory(start, size);
  if (!e) core_direct_driver(-(int64_t)size);
  return e;
}

/* ---- what the driver prints: its own file, a fresh one after 2 MB, so that the last lines are always there ---- */
static void print(const char* text, size_t n) { disk_log(DISK_DRIVER_LOG, text, n); }
static int print_list(const char* format, va_list args) {
  char text[2048];
  int n = vsnprintf(text, sizeof text, format, args);
  if (n > 0) print(text, n < (int)sizeof text ? (size_t)n : sizeof text - 1);
  return n;
}
int gldrv_vprintf(const char* format, va_list args) { return print_list(format, args); }
int gldrv_vfprintf(FILE* f, const char* format, va_list args) { return f == stdout || f == stderr ? print_list(format, args) : vfprintf(f, format, args); }
int gldrv_printf(const char* format, ...) { va_list a; va_start(a, format); int n = print_list(format, a); va_end(a); return n; }
int gldrv_fprintf(FILE* f, const char* format, ...) { va_list a; va_start(a, format); int n = gldrv_vfprintf(f, format, a); va_end(a); return n; }
int gldrv_puts(const char* s) { print(s, strlen(s)); print("\n", 1); return 1; }
int gldrv_fputs(const char* s, FILE* f) { if (f != stdout && f != stderr) return fputs(s, f); print(s, strlen(s)); return 1; }
int gldrv_putchar(int c) { char b = (char)c; print(&b, 1); return c; }
int gldrv_fflush(FILE* f) { return !f || f == stdout || f == stderr ? 0 : fflush(f); } /* written within 0.2 s anyway */

/* ---- settings: from env.txt; only names that belong to the driver ---- */
char* gldrv_getenv(const char* name) {
  static const char* const ours[] = {"PS5", "MESA_", "GALLIUM_", "PSBC", "ST_", "NIR_", "GLSL_", "ACO_"};
  for (size_t i = 0; i < sizeof ours / sizeof *ours; ++i) {
    if (strncmp(name, ours[i], strlen(ours[i]))) continue;
    const char* s = core_getenv(name);
    if (s) return (char*)s;
  }
  if (!strcmp(name, "PS5_SHADER_CACHE_DIR")) return (char*)GUEST_DIR "/shader-cache"; /* compiled shaders of earlier runs */
  if (!strcmp(name, "PS5_SHADER_CACHE_MAX_BYTES")) return (char*)"268435456";
  return NULL;
}

/* ---- the end of the program: the driver gives up when the graphics chip does not answer ---- */
static _Noreturn void give_up(const char* what, int status) {
  disk_log_flush();
  core_notify("The graphics driver stopped. Details: /data/rs3-native/driver.txt");
  core_die("the graphics driver gave up: %s(%d); the reason is at the end of driver.txt", what, status);
}
_Noreturn void gldrv__Exit(int status) { give_up("_Exit", status); }
_Noreturn void gldrv_exit(int status) { give_up("exit", status); }
_Noreturn void gldrv_abort(void) { give_up("abort", 0); }
_Noreturn void gldrv___assert(const char* function, const char* file, int line, const char* text) {
  core_log("graphics driver: %s:%d %s: %s", file, line, function ? function : "?", text);
  give_up("assert", line);
}

/* The same for the C++ library that the driver brings along. */
_Noreturn void __assert(const char* function, const char* file, int line, const char* text) { gldrv___assert(function, file, line, text); }

/* ---- things only debug paths use and an app does not have ---- */
FILE* gldrv_popen(const char* command, const char* mode) { (void)command; (void)mode; errno = ENOSYS; return NULL; }
int gldrv_pclose(FILE* f) { (void)f; errno = ENOSYS; return -1; }
int gldrv_system(const char* command) { (void)command; errno = ENOSYS; return -1; }
int gldrv_isatty(int fd) { (void)fd; errno = ENOTTY; return 0; }
int gldrv_mkstemp(char* path) { (void)path; errno = ENOSYS; return -1; }
int gldrv_mkstemps(char* path, int suffix) { (void)path; (void)suffix; errno = ENOSYS; return -1; }
void gldrv_openlog(const char* name, int options, int facility) { (void)name; (void)options; (void)facility; }
void gldrv_syslog(int priority, const char* format, ...) { (void)priority; (void)format; }

/* Without a wish for the stack size a thread gets 64 KB here: too little for the shader compiler. */
struct new_thread { void* (*run)(void*); void* argument; };
static void* run_thread(void* p) {
  struct new_thread n = *(struct new_thread*)p;
  sigset_t ours; /* the driver blocks all signals in its threads; the profile needs these */
  ps5_free(p);
  sigemptyset(&ours);
  sigaddset(&ours, SIGPROF);
  sigaddset(&ours, SIGINFO);
  pthread_sigmask(SIG_UNBLOCK, &ours, NULL);
  return n.run(n.argument);
}
int gldrv_pthread_create(pthread_t* thread, const pthread_attr_t* wish, void* (*run)(void*), void* argument) {
  pthread_attr_t own;
  struct new_thread* n = core_getenv("RS3N_PROFILE") ? ps5_malloc(sizeof *n) : NULL;
  if (n) { *n = (struct new_thread){run, argument}; run = run_thread; argument = n; }
  if (wish || pthread_attr_init(&own)) return pthread_create(thread, wish, run, argument);
  pthread_attr_setstacksize(&own, (size_t)2 << 20);
  int e = pthread_create(thread, &own, run, argument);
  pthread_attr_destroy(&own);
  return e;
}
