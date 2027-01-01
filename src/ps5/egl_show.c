// SPDX-License-Identifier: GPL-3.0-or-later
/* Puts finished pictures on the screen, with pointer, menu and frame counter on top.
 *
 * Everything here happens in an OpenGL context of our own that shares nothing with the program's: it reads the
 * program's surface as its read surface. So there is no state of the program to save or to restore. */
#include <pthread.h>
#include <string.h>
#include <time.h>
#include "core.h"
#include "egl_local.h"
#include "ps5_sdl.h"

enum { CURSOR = PS5_SDL_LAYERS, PICTURE, TEXTURES };

static struct {
  EGLSurface screen;
  EGLContext context;
  int width, height;            /* of the screen */
  int interval;                 /* what the driver was told last, -1: nothing yet */
  int ready;                    /* 1: the objects below exist, -1: cannot be made */
  GLuint program, vao;
  GLint rect, opaque;
  struct { GLuint name; int width, height; uint32_t change; } texture[TEXTURES];
  struct ps5_sdl_cursor cursor;
} g = {.interval = -1};
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static double now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }

void egl_show_mode(EGLDisplay d) {
  /* The smallest screen size that is not smaller than the window; fixed while the app runs. */
  static const int modes[][2] = {{1920, 1080}, {2560, 1440}, {3840, 2160}};
  int w = 1920, h = 1080, i = 0;
  ps5_sdl_output_size(&w, &h);
  while (i < 2 && (modes[i][0] < w || modes[i][1] < h)) ++i;
  g.width = modes[i][0];
  g.height = modes[i][1];
  egl_host_mode(d, g.width, g.height, ps5_sdl_refresh_rate());
  core_log("EGL: screen %dx%d, %d Hz asked, window %dx%d", g.width, g.height, ps5_sdl_refresh_rate(), w, h);
}

static int open_screen(EGLDisplay d, EGLConfig c) { /* with g_lock */
  static const EGLint attributes[] = {EGL_CONTEXT_MAJOR_VERSION_KHR, 3, EGL_CONTEXT_MINOR_VERSION_KHR, 3,
                                      EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR, EGL_NONE};
  if (g.screen == EGL_NO_SURFACE) g.screen = egl_host_screen(d, c, g.width, g.height);
  if (g.screen == EGL_NO_SURFACE) return 0;
  if (g.context == EGL_NO_CONTEXT) g.context = egl_host_plain_context(d, c, attributes);
  if (g.context != EGL_NO_CONTEXT && !g.ready) egl_host_hz(d);
  return g.context != EGL_NO_CONTEXT;
}

EGLSurface egl_show_direct(EGLDisplay d, EGLConfig c, int width, int height) {
  const char* s = core_getenv("RS3N_DIRECT");
  if (!s || strcmp(s, "1") || width != g.width || height != g.height) return EGL_NO_SURFACE;
  pthread_mutex_lock(&g_lock);
  int ok = open_screen(d, c);
  pthread_mutex_unlock(&g_lock);
  return ok ? g.screen : EGL_NO_SURFACE;
}

/* ---- drawing, in our context ---- */
static GLuint shader(GLenum type, const char* text) {
  GLint ok = 0;
  char why[300] = "";
  GLuint s = glCreateShader(type);
  glShaderSource(s, 1, &text, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) { glGetShaderInfoLog(s, sizeof why, NULL, why); core_log("EGL: overlay shader: %s", why); }
  return s;
}

static void make_objects(void) {
  GLint ok = 0;
  GLuint v = shader(GL_VERTEX_SHADER, "#version 330 core\n"
    "uniform vec4 rect; out vec2 at;\n"
    "void main() { at = vec2(gl_VertexID & 1, gl_VertexID >> 1); gl_Position = vec4(mix(rect.xy, rect.zw, at), 0, 1); }\n");
  GLuint f = shader(GL_FRAGMENT_SHADER, "#version 330 core\n"
    "uniform sampler2D image; uniform float opaque; in vec2 at; out vec4 color;\n"
    "void main() { color = texture(image, at); color.a = max(color.a, opaque); }\n");
  g.program = glCreateProgram();
  glAttachShader(g.program, v);
  glAttachShader(g.program, f);
  glLinkProgram(g.program);
  glDeleteShader(v);
  glDeleteShader(f);
  glGetProgramiv(g.program, GL_LINK_STATUS, &ok);
  g.ready = ok ? 1 : -1;
  if (!ok) { core_log_sync("EGL: the program that shows the picture cannot be made"); return; }
  g.rect = glGetUniformLocation(g.program, "rect");
  g.opaque = glGetUniformLocation(g.program, "opaque");
  glUseProgram(g.program);
  glUniform1i(glGetUniformLocation(g.program, "image"), 0);
  glGenVertexArrays(1, &g.vao);
  glBindVertexArray(g.vao);
  glDisable(GL_DITHER);
  glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); /* colours come multiplied with their alpha */
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
}

/* Binds a texture of this size; returns 1 if it is new and empty. */
static int texture(int i, int w, int h) {
  if (g.texture[i].name && g.texture[i].width == w && g.texture[i].height == h) { glBindTexture(GL_TEXTURE_2D, g.texture[i].name); return 0; }
  if (g.texture[i].name) glDeleteTextures(1, &g.texture[i].name);
  glGenTextures(1, &g.texture[i].name);
  glBindTexture(GL_TEXTURE_2D, g.texture[i].name);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  g.texture[i].width = w;
  g.texture[i].height = h;
  return 1;
}

/* Draws the bound texture into a rectangle of the screen, in pixels from the top left. Row 0 of the texture is at the top
 * unless it is upside down. */
static void draw(double x, double y, double w, double h, int same_size, int upside_down) {
  float left = (float)(2 * x / g.width - 1), right = (float)(2 * (x + w) / g.width - 1);
  float top = (float)(1 - 2 * y / g.height), bottom = (float)(1 - 2 * (y + h) / g.height);
  GLint filter = same_size ? GL_NEAREST : GL_LINEAR;
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
  glUniform4f(g.rect, left, upside_down ? bottom : top, right, upside_down ? top : bottom);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/* Where the program's picture is on the screen: as big as possible with its shape kept. */
struct area { double x, y, w, h; };
static struct area picture_area(int w, int h) {
  struct area a = {0, 0, g.width, g.height};
  if ((int64_t)w * g.height > (int64_t)h * g.width) { a.h = (double)g.width * h / w; a.y = (g.height - a.h) / 2; }
  else { a.w = (double)g.height * w / h; a.x = (g.width - a.w) / 2; }
  return a;
}

static void draw_cursor(const struct egl_surface* s, struct area a) {
  static uint32_t pixels[PS5_SDL_CURSOR_SIDE * PS5_SDL_CURSOR_SIDE];
  const struct ps5_sdl_cursor* c = &g.cursor;
  int fresh = texture(CURSOR, c->width, c->height);
  if (fresh || g.texture[CURSOR].change != c->change) {
    for (int i = 0; i < c->width * c->height; ++i) {
      uint32_t p = c->rgba[i], alpha = p >> 24, q = alpha << 24;
      for (int k = 0; k < 24; k += 8) q |= ((p >> k & 255) * alpha + 127) / 255 << k;
      pixels[i] = q;
    }
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, c->width, c->height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    g.texture[CURSOR].change = c->change;
  }
  double sx = a.w / s->width, sy = a.h / s->height;
  int pixel_exact = a.w == s->width && a.h == s->height; /* also right for whole-number scales of the pointer */
  glUniform1f(g.opaque, 0);
  glEnable(GL_BLEND);
  draw(a.x + (c->x - c->hot_x * c->scale) * sx, a.y + (c->y - c->hot_y * c->scale) * sy, c->width * c->scale * sx, c->height * c->scale * sy, pixel_exact, 0);
  glDisable(GL_BLEND);
}

/* ---- one frame ---- */
static void count_frame(EGLDisplay d, double drawn, double shown) {
  static double start, last, longest, waited;
  static int frames;
  if (!core_debug()) return;
  if (!start) { start = last = shown; egl_host_times(0); }
  if (shown - last > longest) longest = shown - last;
  last = shown;
  waited += shown - drawn;
  if (++frames && shown - start >= 10000) {
    core_log("frames: %.1f per second, longest %.1f ms, showing takes %.2f ms, screen at %d Hz", frames * 1e3 / (shown - start), longest, waited / frames, egl_host_hz(d));
    egl_host_times(frames);
    egl_host_memory();
    egl_host_try();
    start = shown;
    longest = waited = 0;
    frames = 0;
  }
}

static int show(EGLDisplay d, const struct egl_surface* s, int* switched, int later) {
  struct ps5_sdl_overlay layer[PS5_SDL_LAYERS];
  int visible[PS5_SDL_LAYERS], any = 0, ok = 0;
  double drawn = core_debug() ? now_ms() : 0;
  pthread_mutex_lock(&g_lock);
  ps5_sdl_cursor(&g.cursor);
  int pointer = g.cursor.visible && g.cursor.width > 0 && g.cursor.height > 0;
  for (int i = 0; i < PS5_SDL_LAYERS; ++i) any |= visible[i] = ps5_sdl_overlay(i, g.width, g.height, &layer[i]);
  if (s->on_screen && !any && !pointer) { /* nothing to add: the program's own swap */
    if (g.interval != s->interval && eglSwapInterval(d, s->interval)) g.interval = s->interval;
    ok = eglSwapBuffers(d, s->real);
  } else {
    glFlush();
    if (!open_screen(d, s->config)) goto out;
    *switched = !later || egl_host_borrow(g.screen, s->real, g.context);
    if (!*switched || (!later && !eglMakeCurrent(d, g.screen, s->real, g.context))) goto out;
    if (!g.ready) make_objects();
    if (g.ready < 0) goto out;
    struct area a = picture_area(s->width, s->height);
    glViewport(0, 0, g.width, g.height);
    if (!s->on_screen) {
      if (a.w < g.width || a.h < g.height) glClear(GL_COLOR_BUFFER_BIT);
      texture(PICTURE, s->width, s->height);
      glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, s->width, s->height);
      glUniform1f(g.opaque, 1);
      draw(a.x, a.y, a.w, a.h, a.w == s->width && a.h == s->height, 1);
    }
    /* The pointer above the picture, menu and counter above both: the menu has its own marks. */
    if (pointer) draw_cursor(s, a);
    glUniform1f(g.opaque, 1);
    for (int i = PS5_SDL_LAYERS - 1; i >= 0; --i) {
      if (!visible[i]) continue;
      if (texture(i, layer[i].width, layer[i].height) || g.texture[i].change != layer[i].change)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, layer[i].width, layer[i].height, GL_RGBA, GL_UNSIGNED_BYTE, layer[i].rgba);
      g.texture[i].change = layer[i].change;
      draw(layer[i].x, layer[i].y, layer[i].width, layer[i].height, 1, 0);
    }
    if (later) {
      ok = egl_host_show(s->interval);
      g.interval = -1;
    } else {
      if (g.interval != s->interval && eglSwapInterval(d, s->interval)) g.interval = s->interval;
      ok = eglSwapBuffers(d, g.screen);
    }
  }
  if (ok) { __atomic_add_fetch(&core_frames, 1, __ATOMIC_RELAXED); ps5_sdl_frame(); count_frame(d, drawn, core_debug() ? now_ms() : 0); }
out:
  pthread_mutex_unlock(&g_lock);
  return ok;
}

int egl_show(EGLDisplay d, const struct egl_surface* s, int* switched) { return show(d, s, switched, 0); }

/* ---- on the second thread: one picture at a time ---- */
static struct { EGLDisplay d; struct egl_surface s; int busy, failed; } g_later; /* with g_later_lock */
static pthread_mutex_t g_later_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_later_done = PTHREAD_COND_INITIALIZER;

static void run_later(void* unused) {
  int switched = 0;
  (void)unused;
  int ok = show(g_later.d, &g_later.s, &switched, 1);
  if (switched && !egl_host_give_back()) core_die("EGL: the program's context does not come back after a frame on the second thread");
  pthread_mutex_lock(&g_later_lock);
  g_later.failed = !ok;
  g_later.busy = 0;
  pthread_cond_broadcast(&g_later_done);
  pthread_mutex_unlock(&g_later_lock);
}
void egl_show_wait(void) {
  pthread_mutex_lock(&g_later_lock);
  while (g_later.busy) pthread_cond_wait(&g_later_done, &g_later_lock);
  pthread_mutex_unlock(&g_later_lock);
}
int egl_show_later(EGLDisplay d, const struct egl_surface* s) {
  egl_show_wait(); /* so the program is never more than a picture ahead */
  if (g_later.failed) { g_later.failed = 0; return 0; }
  pthread_mutex_lock(&g_lock);
  int ready = g.ready > 0;
  pthread_mutex_unlock(&g_lock);
  if (!ready || s->on_screen) return 0; /* the first picture makes the screen and our objects */
  g_later.d = d;
  g_later.s = *s;
  g_later.busy = 1;
  if (egl_host_later(run_later, NULL)) return 1;
  g_later.busy = 0;
  return 0;
}
