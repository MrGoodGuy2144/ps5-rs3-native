// SPDX-License-Identifier: GPL-3.0-or-later
/* EGL as the client uses it, on top of the driver's EGL.
 *
 * The driver has one screen surface of a fixed size. The program instead gets an off-screen surface of its window's
 * size, and egl_show.c copies that to the screen at every swap. So the program may have several windows, a window can
 * change its size, and menu and pointer are drawn without touching anything of the program's OpenGL state.
 * eglTerminate() ends the program's objects but keeps the driver running: the client calls it once after a short test
 * window, and closing and opening the screen again would only take time. */
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "egl_local.h"
#include "ps5_sdl.h"

#define BIGGEST_WIDTH 3840
#define BIGGEST_HEIGHT 2160
#define MAX_CONTEXTS 128

typedef void (*function)(void);

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER; /* the lists; never held while calling the driver */
static struct egl_surface* g_surfaces;
static EGLContext g_contexts[MAX_CONTEXTS];
static int g_ncontexts;
static int g_open;            /* between eglInitialize and eglTerminate of the program */
static EGLDisplay g_display;  /* the driver's, also our handle */

static __thread struct { EGLint error; EGLenum api; EGLContext context; struct egl_surface *draw, *read; } T;

static EGLBoolean fail(EGLint error) { T.error = error; return EGL_FALSE; }
static EGLBoolean good(void) { T.error = EGL_SUCCESS; return EGL_TRUE; }
/* The driver keeps the current thread's error until it is asked for. */
static EGLBoolean from_driver(EGLBoolean ok) { T.error = ok ? EGL_SUCCESS : eglGetError(); return ok; }

static int display_ok(EGLDisplay d) {
  if (d == EGL_NO_DISPLAY || d != g_display) return fail(EGL_BAD_DISPLAY);
  if (!__atomic_load_n(&g_open, __ATOMIC_ACQUIRE)) return fail(EGL_NOT_INITIALIZED);
  return 1;
}

/* ---- lists ---- */
static struct egl_surface* find(EGLSurface handle) { /* with g_lock */
  for (struct egl_surface* s = g_surfaces; s; s = s->next) if ((EGLSurface)s == handle) return s->destroyed ? NULL : s;
  return NULL;
}
static struct egl_surface* surface_ok(EGLSurface handle) {
  pthread_mutex_lock(&g_lock);
  struct egl_surface* s = find(handle);
  pthread_mutex_unlock(&g_lock);
  if (!s) fail(EGL_BAD_SURFACE);
  return s;
}
/* Adds `by` to the users of the surface and frees it when it is destroyed and unused. */
static void use(struct egl_surface* s, int by) {
  if (!s) return;
  int gone = 0;
  pthread_mutex_lock(&g_lock);
  s->current += by;
  if (s->destroyed && s->current <= 0) {
    for (struct egl_surface** p = &g_surfaces; *p; p = &(*p)->next) if (*p == s) { *p = s->next; gone = 1; break; }
  }
  pthread_mutex_unlock(&g_lock);
  if (!gone) return;
  if (!s->on_screen) eglDestroySurface(g_display, s->real);
  free(s);
}
static struct egl_surface* add_surface(EGLSurface real, EGLConfig config, int w, int h) {
  struct egl_surface* s = calloc(1, sizeof *s);
  if (!s) { eglDestroySurface(g_display, real); fail(EGL_BAD_ALLOC); return NULL; }
  s->real = real; s->config = config; s->width = w; s->height = h; s->interval = 1;
  pthread_mutex_lock(&g_lock);
  s->next = g_surfaces;
  g_surfaces = s;
  pthread_mutex_unlock(&g_lock);
  good();
  return s;
}

/* ---- display and configurations ---- */
EGLDisplay ps5_eglGetDisplay(void* native) {
  if (native && !ps5_sdl_is_native_display(native)) { good(); return EGL_NO_DISPLAY; }
  EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  pthread_mutex_lock(&g_lock);
  g_display = d;
  pthread_mutex_unlock(&g_lock);
  good();
  return d;
}

EGLBoolean ps5_eglInitialize(EGLDisplay d, EGLint* major, EGLint* minor) {
  static pthread_mutex_t opening = PTHREAD_MUTEX_INITIALIZER;
  static EGLint version[2]; /* 0.0 until the driver runs */
  if (d == EGL_NO_DISPLAY || d != g_display) return fail(EGL_BAD_DISPLAY);
  pthread_mutex_lock(&opening);
  if (!version[0]) {
    egl_host_settings();
    egl_show_mode(d);
    if (!eglInitialize(d, &version[0], &version[1])) {
      T.error = eglGetError();
      version[0] = 0;
      pthread_mutex_unlock(&opening);
      core_log_sync("EGL: the graphics driver does not start, error 0x%04x", (unsigned)T.error);
      return EGL_FALSE;
    }
    core_log("EGL: driver started, version %d.%d", version[0], version[1]);
    egl_host_memory();
  }
  pthread_mutex_unlock(&opening);
  __atomic_store_n(&g_open, 1, __ATOMIC_RELEASE);
  if (major) *major = version[0];
  if (minor) *minor = version[1];
  return good();
}

static void drop_surface(struct egl_surface* s) {
  pthread_mutex_lock(&g_lock);
  s->destroyed = 1;
  pthread_mutex_unlock(&g_lock);
  use(s, 0);
}

EGLBoolean ps5_eglTerminate(EGLDisplay d) {
  if (d == EGL_NO_DISPLAY || d != g_display) return fail(EGL_BAD_DISPLAY);
  if (!__atomic_exchange_n(&g_open, 0, __ATOMIC_ACQ_REL)) return good();
  egl_show_wait();
  EGLContext contexts[MAX_CONTEXTS];
  pthread_mutex_lock(&g_lock);
  int n = g_ncontexts;
  memcpy(contexts, g_contexts, sizeof contexts);
  g_ncontexts = 0;
  pthread_mutex_unlock(&g_lock);
  /* What is current somewhere lives on until that thread lets go of it, as EGL wants. */
  for (int i = 0; i < n; ++i) eglDestroyContext(d, contexts[i]);
  for (;;) {
    pthread_mutex_lock(&g_lock);
    struct egl_surface* s = g_surfaces;
    while (s && s->destroyed) s = s->next;
    pthread_mutex_unlock(&g_lock);
    if (!s) break;
    drop_surface(s);
  }
  return good();
}

EGLint ps5_eglGetError(void) { EGLint e = T.error ? T.error : EGL_SUCCESS; T.error = EGL_SUCCESS; return e; }

const char* ps5_eglQueryString(EGLDisplay d, EGLint name) {
  if (d == EGL_NO_DISPLAY) { /* questions about EGL itself, which the driver does not answer */
    if (name == EGL_EXTENSIONS) { good(); return "EGL_EXT_client_extensions EGL_KHR_client_get_all_proc_addresses"; }
    fail(EGL_BAD_DISPLAY);
    return NULL;
  }
  if (!display_ok(d)) return NULL;
  const char* s = eglQueryString(d, name);
  from_driver(s != NULL);
  return s;
}

EGLBoolean ps5_eglGetConfigs(EGLDisplay d, EGLConfig* configs, EGLint size, EGLint* count) {
  if (!display_ok(d)) return EGL_FALSE;
  return from_driver(eglGetConfigs(d, configs, size, count));
}

EGLBoolean ps5_eglChooseConfig(EGLDisplay d, const EGLint* attributes, EGLConfig* configs, EGLint size, EGLint* count) {
  if (!display_ok(d)) return EGL_FALSE;
  /* Without EGL_RENDERABLE_TYPE, EGL means OpenGL ES. Mesa finds configurations that can do both, the driver here has
   * only OpenGL ones. The last of two equal attributes counts, so what the program says itself wins. */
  EGLint list[96];
  int n = 0;
  for (const EGLint* a = egl_host_attributes; *a != EGL_NONE; ++a) list[n++] = *a;
  for (const EGLint* a = attributes; a && *a != EGL_NONE; a += 2) {
    if (n > 92) return fail(EGL_BAD_ATTRIBUTE);
    int k = 0;
    while (k < n && list[k] != a[0]) k += 2; /* once each: not every EGL takes repeated names */
    list[k] = a[0];
    list[k + 1] = a[1];
    if (k == n) n += 2;
  }
  list[n] = EGL_NONE;
  return from_driver(eglChooseConfig(d, list, configs, size, count));
}

EGLBoolean ps5_eglBindAPI(EGLenum api) {
  if (!from_driver(eglBindAPI(api))) { CORE_LOG_ONCE("EGL: eglBindAPI(0x%04x) refused", api); return EGL_FALSE; }
  T.api = api;
  return EGL_TRUE;
}

/* ---- surfaces ---- */
static EGLSurface offscreen(EGLDisplay d, EGLConfig c, int w, int h) {
  const EGLint list[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
  return eglCreatePbufferSurface(d, c, list);
}

/* The size a window's surface must have now. Returns 0 if the window is gone. */
static int wanted_size(int window, int* w, int* h) {
  if (ps5_sdl_window_size(window, w, h)) return 0;
  if (*w > BIGGEST_WIDTH) *w = BIGGEST_WIDTH;
  if (*h > BIGGEST_HEIGHT) *h = BIGGEST_HEIGHT;
  if (*w < 1) *w = 1;
  if (*h < 1) *h = 1;
  return 1;
}

/* Gives a window's surface its window's size. Returns the old driver surface, which the caller destroys once no
 * context uses it, or EGL_NO_SURFACE if nothing changed. */
static EGLSurface follow_window(EGLDisplay d, struct egl_surface* s) {
  int w, h;
  if (!s->window || !wanted_size(s->window, &w, &h) || (w == s->width && h == s->height)) return EGL_NO_SURFACE;
  EGLSurface real = offscreen(d, s->config, w, h);
  if (real == EGL_NO_SURFACE) {
    CORE_LOG_ONCE("EGL: no surface of %dx%d for the window's new size, error 0x%04x", w, h, (unsigned)eglGetError());
    return EGL_NO_SURFACE;
  }
  core_log("EGL: window %d has a new size: %dx%d, was %dx%d", s->window, w, h, s->width, s->height);
  EGLSurface old = s->on_screen ? EGL_NO_SURFACE : s->real;
  s->real = real; s->width = w; s->height = h; s->on_screen = 0;
  return old;
}

EGLSurface ps5_eglCreateWindowSurface(EGLDisplay d, EGLConfig c, uint64_t native, const EGLint* attributes) {
  int w, h, window = ps5_sdl_window_from_native(native);
  if (!display_ok(d)) return EGL_NO_SURFACE;
  if (!window || !wanted_size(window, &w, &h)) { fail(EGL_BAD_NATIVE_WINDOW); return EGL_NO_SURFACE; }
  for (const EGLint* a = attributes; a && *a != EGL_NONE; a += 2) if (a[0] != EGL_RENDER_BUFFER) { fail(EGL_BAD_ATTRIBUTE); return EGL_NO_SURFACE; }
  pthread_mutex_lock(&g_lock);
  int taken = 0;
  for (struct egl_surface* s = g_surfaces; s; s = s->next) taken |= s->window == window && !s->destroyed;
  pthread_mutex_unlock(&g_lock);
  if (taken) { fail(EGL_BAD_ALLOC); return EGL_NO_SURFACE; } /* one surface per window */
  EGLSurface real = ps5_sdl_window_is_main(window) ? egl_show_direct(d, c, w, h) : EGL_NO_SURFACE;
  int direct = real != EGL_NO_SURFACE;
  if (!direct) real = offscreen(d, c, w, h);
  if (real == EGL_NO_SURFACE) { from_driver(EGL_FALSE); return EGL_NO_SURFACE; }
  struct egl_surface* s = add_surface(real, c, w, h);
  if (!s) return EGL_NO_SURFACE;
  s->window = window;
  s->on_screen = direct;
  core_log("EGL: surface of %dx%d for window %d%s", w, h, window, direct ? ", drawn directly to the screen" : "");
  return (EGLSurface)s;
}

EGLSurface ps5_eglCreatePbufferSurface(EGLDisplay d, EGLConfig c, const EGLint* attributes) {
  if (!display_ok(d)) return EGL_NO_SURFACE;
  EGLSurface real = eglCreatePbufferSurface(d, c, attributes);
  if (real == EGL_NO_SURFACE) { from_driver(EGL_FALSE); return EGL_NO_SURFACE; }
  EGLint w = 0, h = 0;
  eglQuerySurface(d, real, EGL_WIDTH, &w);
  eglQuerySurface(d, real, EGL_HEIGHT, &h);
  return (EGLSurface)add_surface(real, c, w, h);
}

EGLBoolean ps5_eglDestroySurface(EGLDisplay d, EGLSurface handle) {
  struct egl_surface* s;
  if (!display_ok(d) || !(s = surface_ok(handle))) return EGL_FALSE;
  egl_show_wait();
  drop_surface(s);
  return good();
}

EGLBoolean ps5_eglQuerySurface(EGLDisplay d, EGLSurface handle, EGLint attribute, EGLint* value) {
  struct egl_surface* s;
  if (!display_ok(d) || !(s = surface_ok(handle))) return EGL_FALSE;
  if (!value) return fail(EGL_BAD_PARAMETER);
  if (attribute != EGL_WIDTH && attribute != EGL_HEIGHT) return from_driver(eglQuerySurface(d, s->real, attribute, value));
  /* The size of the picture being drawn. After a change of the window's size the swap has already renewed it. */
  *value = attribute == EGL_WIDTH ? s->width : s->height;
  return good();
}

/* ---- contexts ---- */
EGLContext ps5_eglCreateContext(EGLDisplay d, EGLConfig c, EGLContext share, const EGLint* attributes) {
  if (!display_ok(d)) return EGL_NO_CONTEXT;
  EGLContext x = eglCreateContext(d, c, share, attributes);
  if (x == EGL_NO_CONTEXT) { from_driver(EGL_FALSE); core_log("EGL: no context, error 0x%04x", (unsigned)T.error); return x; }
  pthread_mutex_lock(&g_lock);
  int room = g_ncontexts < MAX_CONTEXTS;
  if (room) g_contexts[g_ncontexts++] = x;
  pthread_mutex_unlock(&g_lock);
  if (!room) { eglDestroyContext(d, x); fail(EGL_BAD_ALLOC); core_log("EGL: more than %d contexts", MAX_CONTEXTS); return EGL_NO_CONTEXT; }
  good();
  return x;
}

EGLBoolean ps5_eglDestroyContext(EGLDisplay d, EGLContext x) {
  if (!display_ok(d)) return EGL_FALSE;
  int found = 0;
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < g_ncontexts; ++i) if (g_contexts[i] == x) { g_contexts[i] = g_contexts[--g_ncontexts]; found = 1; break; }
  pthread_mutex_unlock(&g_lock);
  if (!found) return fail(EGL_BAD_CONTEXT);
  return from_driver(eglDestroyContext(d, x));
}

static void now_current(EGLContext x, struct egl_surface* draw, struct egl_surface* read) {
  struct egl_surface *old_draw = T.draw, *old_read = T.read;
  use(draw, 1);
  use(read, 1);
  T.context = x; T.draw = draw; T.read = read;
  use(old_draw, -1);
  use(old_read, -1);
}

EGLBoolean ps5_eglMakeCurrent(EGLDisplay d, EGLSurface draw_handle, EGLSurface read_handle, EGLContext x) {
  struct egl_surface *draw = NULL, *read = NULL;
  egl_show_wait();
  if (x == EGL_NO_CONTEXT && draw_handle == EGL_NO_SURFACE && read_handle == EGL_NO_SURFACE) {
    if (d == EGL_NO_DISPLAY || d != g_display) return fail(EGL_BAD_DISPLAY); /* also allowed after eglTerminate */
    if (!eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT)) return from_driver(EGL_FALSE);
    now_current(EGL_NO_CONTEXT, NULL, NULL);
    return good();
  }
  if (!display_ok(d)) return EGL_FALSE;
  if (draw_handle != EGL_NO_SURFACE && !(draw = surface_ok(draw_handle))) return EGL_FALSE;
  if (read_handle != EGL_NO_SURFACE && !(read = surface_ok(read_handle))) return EGL_FALSE;
  EGLSurface old = draw && !draw->current ? follow_window(d, draw) : EGL_NO_SURFACE;
  EGLBoolean ok = from_driver(eglMakeCurrent(d, draw ? draw->real : EGL_NO_SURFACE, read ? read->real : EGL_NO_SURFACE, x));
  if (old != EGL_NO_SURFACE) eglDestroySurface(d, old);
  if (ok) now_current(x, draw, read);
  return ok;
}

void egl_thread_ends(void) {
  if (T.context == EGL_NO_CONTEXT) return;
  /* Otherwise the driver would think for ever that a dead thread uses the context. */
  eglMakeCurrent(g_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
  now_current(EGL_NO_CONTEXT, NULL, NULL);
}

/* ---- the rest of EGL 1.4 ---- The client does not import these, it asks eglGetProcAddress for every function there
 * is and calls some without looking at the answer. Later and extension functions are NULL: nothing advertises them. */
EGLContext ps5_eglGetCurrentContext(void) { good(); return T.context; }
EGLDisplay ps5_eglGetCurrentDisplay(void) { good(); return T.context == EGL_NO_CONTEXT ? EGL_NO_DISPLAY : g_display; }
EGLSurface ps5_eglGetCurrentSurface(EGLint which) {
  if (which != EGL_DRAW && which != EGL_READ) { fail(EGL_BAD_PARAMETER); return EGL_NO_SURFACE; }
  good();
  return (EGLSurface)(which == EGL_DRAW ? T.draw : T.read);
}
EGLenum ps5_eglQueryAPI(void) { good(); return T.api ? T.api : EGL_OPENGL_ES_API; }
EGLBoolean ps5_eglGetConfigAttrib(EGLDisplay d, EGLConfig c, EGLint attribute, EGLint* value) {
  if (!display_ok(d)) return EGL_FALSE;
  if (!value) return fail(EGL_BAD_PARAMETER);
  return from_driver(eglGetConfigAttrib(d, c, attribute, value));
}
EGLBoolean ps5_eglQueryContext(EGLDisplay d, EGLContext x, EGLint attribute, EGLint* value) {
  if (!display_ok(d)) return EGL_FALSE;
  if (!value) return fail(EGL_BAD_PARAMETER);
  return from_driver(eglQueryContext(d, x, attribute, value));
}
EGLBoolean ps5_eglWaitClient(void) { if (T.context != EGL_NO_CONTEXT) glFinish(); return good(); }
EGLBoolean ps5_eglWaitGL(void) { return ps5_eglWaitClient(); }
EGLBoolean ps5_eglWaitNative(EGLint engine) { return engine == EGL_CORE_NATIVE_ENGINE ? good() : fail(EGL_BAD_PARAMETER); }
EGLBoolean ps5_eglReleaseThread(void) { egl_thread_ends(); T.api = 0; return good(); }
EGLBoolean ps5_eglSurfaceAttrib(EGLDisplay d, EGLSurface handle, EGLint attribute, EGLint value) {
  (void)value;
  if (!display_ok(d) || !surface_ok(handle)) return EGL_FALSE;
  return attribute == EGL_SWAP_BEHAVIOR || attribute == EGL_MIPMAP_LEVEL || attribute == EGL_MULTISAMPLE_RESOLVE ? good() : fail(EGL_BAD_ATTRIBUTE);
}
/* Pictures of other kinds do not exist here. */
EGLBoolean ps5_eglBindTexImage(EGLDisplay d, EGLSurface s, EGLint buffer) { (void)buffer; return display_ok(d) && surface_ok(s) ? fail(EGL_BAD_MATCH) : EGL_FALSE; }
EGLBoolean ps5_eglReleaseTexImage(EGLDisplay d, EGLSurface s, EGLint buffer) { return ps5_eglBindTexImage(d, s, buffer); }
EGLBoolean ps5_eglCopyBuffers(EGLDisplay d, EGLSurface s, uint64_t pixmap) { (void)pixmap; return display_ok(d) && surface_ok(s) ? fail(EGL_BAD_NATIVE_PIXMAP) : EGL_FALSE; }
EGLSurface ps5_eglCreatePixmapSurface(EGLDisplay d, EGLConfig c, uint64_t pixmap, const EGLint* attributes) {
  (void)c; (void)pixmap; (void)attributes;
  if (display_ok(d)) fail(EGL_BAD_NATIVE_PIXMAP);
  return EGL_NO_SURFACE;
}
EGLSurface ps5_eglCreatePbufferFromClientBuffer(EGLDisplay d, EGLenum type, void* buffer, EGLConfig c, const EGLint* attributes) {
  (void)type; (void)buffer; (void)c; (void)attributes;
  if (display_ok(d)) fail(EGL_BAD_PARAMETER);
  return EGL_NO_SURFACE;
}

/* ---- showing pictures ---- */
EGLBoolean ps5_eglSwapInterval(EGLDisplay d, EGLint interval) {
  if (!display_ok(d)) return EGL_FALSE;
  if (T.context == EGL_NO_CONTEXT) return fail(EGL_BAD_CONTEXT);
  if (!T.draw) return fail(EGL_BAD_SURFACE);
  T.draw->interval = interval > 0; /* the configurations say 0 to 1, and EGL limits to that silently */
  return good();
}

EGLBoolean ps5_eglSwapBuffers(EGLDisplay d, EGLSurface handle) {
  static int failed; /* in a row */
  struct egl_surface* s;
  if (!display_ok(d) || !(s = surface_ok(handle))) return EGL_FALSE;
  if (!s->window) return good(); /* no effect on a pbuffer */
  if (s != T.draw) return fail(EGL_BAD_SURFACE);
  int switched = 0, shown = 1;
  EGLint error = EGL_SUCCESS;
  if (ps5_sdl_window_is_main(s->window)) {
    int w, h;
    egl_host_gl_thread();
    if (wanted_size(s->window, &w, &h) && w == s->width && h == s->height && s->real == eglGetCurrentSurface(EGL_DRAW) && egl_show_later(d, s)) { failed = 0; return good(); }
    shown = egl_show(d, s, &switched);
    if (!shown) error = eglGetError();
  } else glFlush();
  EGLSurface old = follow_window(d, s);
  if ((switched || old != EGL_NO_SURFACE || s->real != eglGetCurrentSurface(EGL_DRAW)) &&
      !eglMakeCurrent(d, s->real, T.read ? T.read->real : s->real, T.context))
    core_die("EGL: the program's context does not come back after a frame, error 0x%04x", (unsigned)eglGetError());
  if (old != EGL_NO_SURFACE) eglDestroySurface(d, old);
  if (shown) { failed = 0; return good(); }
  if (!failed++) core_log_sync("EGL: a frame could not be shown, error 0x%04x", (unsigned)error);
  if (failed == 30) { core_log_sync("EGL: 30 frames in a row could not be shown, asking the program to end"); ps5_sdl_request_quit(); }
  return fail(error == EGL_SUCCESS ? EGL_BAD_SURFACE : error);
}

/* ---- function lookup ---- */
/* The driver may call this on any of its threads, so the program's per-thread block must be there first. */
struct debug_target { GLDEBUGPROC call; const void* user; };
static void APIENTRY debug_message(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* text, const void* p) {
  const struct debug_target* t = p;
  guest_thread_enter();
  t->call(source, type, id, severity, length, text, t->user);
}
static void APIENTRY debug_callback(GLDEBUGPROC call, const void* user) {
  static struct debug_target targets[64]; /* one per pair, for good: contexts keep pointing to them */
  struct debug_target* t = NULL;
  if (!call) { glDebugMessageCallback(NULL, NULL); return; }
  pthread_mutex_lock(&g_lock);
  for (int i = 0; i < 64 && !t; ++i) if (!targets[i].call || (targets[i].call == call && targets[i].user == user)) t = &targets[i];
  if (t) { t->call = call; t->user = user; }
  pthread_mutex_unlock(&g_lock);
  if (t) glDebugMessageCallback(debug_message, t);
  else CORE_LOG_ONCE("OpenGL: more than 64 different debug callbacks, the last ones are not called");
}

/* With PS5GL_TRACE=1: the sources of every linked program, in shaders/program-stage.glsl. The driver's report about a
 * drawing command that hangs names its shaders after the program ("GLSL12"). */
static void APIENTRY link_program(GLuint program) {
  GLuint shaders[6];
  GLsizei n = 0;
  glGetAttachedShaders(program, 6, &n, shaders);
  for (GLsizei i = 0; i < n; ++i) {
    GLint type = 0, size = 0;
    glGetShaderiv(shaders[i], GL_SHADER_TYPE, &type);
    glGetShaderiv(shaders[i], GL_SHADER_SOURCE_LENGTH, &size);
    char* text = size > 1 ? malloc((size_t)size) : NULL;
    if (!text) continue;
    glGetShaderSource(shaders[i], size, NULL, text);
    egl_host_save_shader(program, (unsigned)type, text, (size_t)size - 1);
    free(text);
  }
  glLinkProgram(program);
}

/* With RS3N_DEBUG=1 the functions get counted stubs, so that crash reports show the last calls. One stub per name. */
static function counted(const char* name, function f) {
  static struct { const char* name; function stub; } known[900]; /* the loader has 2048 stubs in all */
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  static int n;
  int i = 0;
  pthread_mutex_lock(&lock);
  while (i < n && strcmp(known[i].name, name)) ++i;
  if (i < n) f = known[i].stub;
  else if (n < 900) {
    char* copy = strdup(name);
    if (copy) { f = (function)core_stub(copy, (void*)f); known[n].name = copy; known[n++].stub = f; }
  }
  pthread_mutex_unlock(&lock);
  return f;
}

function ps5_eglGetProcAddress(const char* name) {
  good();
  if (!name) return NULL;
  if (!strncmp(name, "egl", 3)) return (function)core_import(name); /* ours, as imported; NULL for all others */
  if (strncmp(name, "gl", 2) || !egl_host_has_gl(name)) return NULL;
  if (!strcmp(name, "glDebugMessageCallback") || !strcmp(name, "glDebugMessageCallbackARB")) return (function)debug_callback;
  function f = (function)eglGetProcAddress(name);
  const char* trace = core_getenv("PS5GL_TRACE");
  if (trace && *trace == '1' && !strcmp(name, "glLinkProgram")) f = (function)link_program;
  return f && core_debug() ? counted(name, f) : f;
}
