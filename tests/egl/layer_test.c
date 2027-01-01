// SPDX-License-Identifier: GPL-3.0-or-later
/* egl.c and egl_show.c on Mesa's software driver, with a scripted window, pointer, menu and frame counter. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pc.h"
#include "ps5_sdl.h"

/* ---- the SDL area, scripted ---- */
static int win_w = 1920, win_h = 1080, out_w = 1920, out_h = 1080, frames, quits;
static struct ps5_sdl_cursor pointer;
static struct { int on; struct ps5_sdl_overlay o; } layer[PS5_SDL_LAYERS];
static int asked[PS5_SDL_LAYERS], asked_w, asked_h;
void ps5_sdl_output_size(int* w, int* h) { *w = out_w; *h = out_h; }
int ps5_sdl_refresh_rate(void) { return 120; }
int ps5_sdl_window_from_native(uint64_t n) { return n == 0x400001 ? 1 : n == 0x400002 ? 2 : 0; }
int ps5_sdl_is_native_display(const void* d) { return d == (void*)0x1234; }
int ps5_sdl_window_is_main(int id) { return id == 1; }
int ps5_sdl_window_size(int id, int* w, int* h) { if (id == 2) { *w = 320; *h = 200; return 0; } *w = win_w; *h = win_h; return id == 1 ? 0 : -1; }
int ps5_sdl_cursor(struct ps5_sdl_cursor* c) { int fresh = c->change != pointer.change; *c = pointer; return fresh; }
int ps5_sdl_overlay(int i, int w, int h, struct ps5_sdl_overlay* o) { asked[i]++; asked_w = w; asked_h = h; *o = layer[i].o; return layer[i].on; }
void ps5_sdl_frame(void) { frames++; }
void ps5_sdl_request_quit(void) { quits++; }

/* ---- the layer's functions ---- */
typedef void (*function)(void);
EGLDisplay ps5_eglGetDisplay(void*);
EGLBoolean ps5_eglInitialize(EGLDisplay, EGLint*, EGLint*), ps5_eglTerminate(EGLDisplay), ps5_eglBindAPI(EGLenum);
EGLint ps5_eglGetError(void);
const char* ps5_eglQueryString(EGLDisplay, EGLint);
EGLBoolean ps5_eglGetConfigs(EGLDisplay, EGLConfig*, EGLint, EGLint*), ps5_eglChooseConfig(EGLDisplay, const EGLint*, EGLConfig*, EGLint, EGLint*);
EGLSurface ps5_eglCreateWindowSurface(EGLDisplay, EGLConfig, uint64_t, const EGLint*), ps5_eglCreatePbufferSurface(EGLDisplay, EGLConfig, const EGLint*);
EGLBoolean ps5_eglDestroySurface(EGLDisplay, EGLSurface), ps5_eglQuerySurface(EGLDisplay, EGLSurface, EGLint, EGLint*);
EGLContext ps5_eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint*);
EGLBoolean ps5_eglDestroyContext(EGLDisplay, EGLContext), ps5_eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
EGLBoolean ps5_eglSwapInterval(EGLDisplay, EGLint), ps5_eglSwapBuffers(EGLDisplay, EGLSurface);
function ps5_eglGetProcAddress(const char*);

static int bad;
#define CHECK(x) do { if (!(x)) { bad++; printf("line %d: %s\n", __LINE__, #x); } } while (0)
#define FAILS(call, error) do { CHECK(!(call)); EGLint e_ = ps5_eglGetError(); if (e_ != (error)) { bad++; printf("line %d: error 0x%04x for %s\n", __LINE__, e_, #call); } } while (0)

static EGLDisplay d;
static EGLConfig config;
static EGLContext observer; /* of the driver, not of the layer: looks at the screen */

static EGLContext context(EGLContext share) {
  static const EGLint a[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 5, EGL_CONTEXT_OPENGL_PROFILE_MASK, 1, EGL_NONE};
  return ps5_eglCreateContext(d, config, share, a);
}

/* Looks at the screen: pixels counted from the top left. Leaves the driver's current context as it was. */
static unsigned char* screen;
static void look(void) {
  EGLContext c = eglGetCurrentContext();
  EGLSurface a = eglGetCurrentSurface(EGL_DRAW), b = eglGetCurrentSurface(EGL_READ);
  static const EGLint v[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE};
  if (!observer) observer = eglCreateContext(d, config, EGL_NO_CONTEXT, v);
  screen = realloc(screen, (size_t)pc_width * pc_height * 4);
  CHECK(eglMakeCurrent(d, pc_screen, pc_screen, observer));
  glReadPixels(0, 0, pc_width, pc_height, GL_RGBA, GL_UNSIGNED_BYTE, screen);
  CHECK(eglMakeCurrent(d, a, b, c));
}
static int at(int x, int y, int r, int g, int b) {
  const unsigned char* p = screen + 4 * ((pc_height - 1 - y) * pc_width + x);
  int ok = abs(p[0] - r) < 3 && abs(p[1] - g) < 3 && abs(p[2] - b) < 3;
  if (!ok) printf("  screen %d,%d: %d %d %d, expected %d %d %d\n", x, y, p[0], p[1], p[2], r, g, b);
  return ok;
}

/* The program's picture: four colours, and one white line of one pixel at the top. */
static void picture(int w, int h) {
  static const float c[4][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {1, 1, 0}}; /* top left, top right, bottom left, bottom right */
  glEnable(GL_SCISSOR_TEST);
  for (int i = 0; i < 4; ++i) {
    glScissor(i & 1 ? w / 2 : 0, i & 2 ? 0 : h / 2, w / 2, h / 2);
    glClearColor(c[i][0], c[i][1], c[i][2], 0); /* alpha 0: the screen must not care */
    glClear(GL_COLOR_BUFFER_BIT);
  }
  glScissor(0, h - 1, w, 1);
  glClearColor(1, 1, 1, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glDisable(GL_SCISSOR_TEST);
}
static int four_colors(int x, int y, int w, int h) {
  return at(x + w / 4, y + h / 4, 255, 0, 0) & at(x + 3 * w / 4, y + h / 4, 0, 255, 0) & at(x + w / 4, y + 3 * h / 4, 0, 0, 255) & at(x + 3 * w / 4, y + 3 * h / 4, 255, 255, 0);
}

/* ---- all state there is: every number up to 0x94ff (Mesa crashes at 0x959a), as value, as switch, and per index ---- */
#define NAMES 0x9500
struct everything { GLint64 value[NAMES][16]; char known[NAMES], enabled[NAMES], indexed[NAMES][4]; GLint64 index_value[NAMES][4]; GLint draw_buffer[8]; float range[2], line; };
static void read_everything(struct everything* s) {
  memset(s, 0, sizeof *s);
  while (glGetError()) {}
  for (int i = 0; i < NAMES; ++i) {
    if (i == GL_TIMESTAMP) continue;
    if (i >= 0x9047 && i <= 0x904b) continue; /* free graphics memory */
    if (i >= 0x87fb && i <= 0x87fd) continue; /* the same, another maker's numbers */
    glGetInteger64v((GLenum)i, s->value[i]);
    s->known[i] = glGetError() == 0;
    if (!s->known[i]) memset(s->value[i], 0, sizeof s->value[i]);
    s->enabled[i] = (char)glIsEnabled((GLenum)i);
    if (glGetError()) s->enabled[i] = 9;
    for (GLuint k = 0; k < 4; ++k) {
      GLint64 v[16] = {0};
      glGetInteger64i_v((GLenum)i, k, v);
      s->indexed[i][k] = glGetError() == 0;
      s->index_value[i][k] = s->indexed[i][k] ? v[0] ^ v[1] << 16 ^ v[2] << 32 ^ v[3] << 48 : 0;
    }
  }
  glGetFloatv(GL_DEPTH_RANGE, s->range);
  glGetFloatv(GL_LINE_WIDTH, &s->line);
  for (int i = 0; i < 8; ++i) glGetIntegerv(GL_DRAW_BUFFER0 + (GLenum)i, &s->draw_buffer[i]);
}
static int compare_everything(const struct everything* a, const struct everything* b, int* known) {
  int differ = 0;
  *known = 0;
  for (int i = 0; i < NAMES; ++i) {
    *known += a->known[i];
    if (a->known[i] == b->known[i] && a->enabled[i] == b->enabled[i] && !memcmp(a->value[i], b->value[i], sizeof a->value[i]) &&
        !memcmp(a->indexed[i], b->indexed[i], 4) && !memcmp(a->index_value[i], b->index_value[i], sizeof a->index_value[i])) continue;
    differ++;
    printf("  state 0x%04x was %lld, is %lld\n", i, (long long)a->value[i][0], (long long)b->value[i][0]);
  }
  return differ + (memcmp(a->range, b->range, sizeof a->range + sizeof a->line + 0) != 0) + (memcmp(a->draw_buffer, b->draw_buffer, sizeof a->draw_buffer) != 0);
}

/* A state as unusual as possible. */
static void unusual(void) {
  GLuint t[2], s, v, f, b[2], p;
  static const char* code = "#version 330 core\nvoid main() { gl_Position = vec4(0); }\n";
  glGenTextures(2, t); glGenSamplers(1, &s); glGenVertexArrays(1, &v); glGenFramebuffers(1, &f); glGenBuffers(2, b);
  for (int i = 0; i < 2; ++i) { glBindTexture(GL_TEXTURE_2D, t[i]); glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 16, 16); }
  glBindSampler(0, s);
  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, t[0]);
  glBindSampler(3, s);
  glBindVertexArray(v);
  glBindBuffer(GL_ARRAY_BUFFER, b[0]);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, b[1]);
  glBindBuffer(GL_PIXEL_PACK_BUFFER, b[1]);
  glBindFramebuffer(GL_FRAMEBUFFER, f);
  glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t[1], 0);
  p = glCreateProgram();
  GLuint o = glCreateShader(GL_VERTEX_SHADER);
  glShaderSource(o, 1, &code, NULL); glCompileShader(o); glAttachShader(p, o); glLinkProgram(p); glUseProgram(p);
  static const GLenum on[] = {GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_FRAMEBUFFER_SRGB, GL_RASTERIZER_DISCARD, GL_PRIMITIVE_RESTART,
                              GL_COLOR_LOGIC_OP, GL_DEPTH_CLAMP, GL_POLYGON_OFFSET_FILL, GL_TEXTURE_CUBE_MAP_SEAMLESS, GL_SAMPLE_MASK, GL_CLIP_DISTANCE0};
  for (size_t i = 0; i < sizeof on / sizeof *on; ++i) glEnable(on[i]);
  glClipControl(GL_UPPER_LEFT, GL_ZERO_TO_ONE);
  glColorMask(0, 1, 0, 0); glDepthMask(0); glStencilMask(0x5a); glSampleMaski(0, 0);
  glViewport(7, 8, 9, 10); glScissor(1, 2, 3, 4); glDepthRange(0.25, 0.5); glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
  glBlendFuncSeparate(GL_DST_COLOR, GL_ZERO, GL_ONE, GL_SRC_ALPHA); glBlendEquation(GL_FUNC_SUBTRACT); glCullFace(GL_FRONT_AND_BACK); glLogicOp(GL_XOR);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 77); glPixelStorei(GL_UNPACK_ALIGNMENT, 1); glPixelStorei(GL_UNPACK_SKIP_ROWS, 5); glPixelStorei(GL_PACK_SKIP_PIXELS, 6);
  glPrimitiveRestartIndex(5); glProvokingVertex(GL_FIRST_VERTEX_CONVENTION); glClearColor(0.1f, 0.2f, 0.3f, 0.4f);
}

static uint32_t menu_pixels[400 * 300], fps_pixels[80 * 30];
static void solid(uint32_t* p, int n, uint32_t c) { while (n--) *p++ = c; }
static void overlays(int on) {
  solid(menu_pixels, 400 * 300, 0xff804020);          /* R 0x20, G 0x40, B 0x80 */
  for (int i = 0; i < 400; ++i) menu_pixels[i] = 0xffff00ff; /* its first row, the top: magenta */
  solid(fps_pixels, 80 * 30, 0xff00ffff);             /* yellow */
  layer[PS5_SDL_LAYER_MENU].on = layer[PS5_SDL_LAYER_FPS].on = on;
  layer[PS5_SDL_LAYER_MENU].o = (struct ps5_sdl_overlay){700, 400, 400, 300, 1, menu_pixels};
  layer[PS5_SDL_LAYER_FPS].o = (struct ps5_sdl_overlay){10, 10, 80, 30, 1, fps_pixels};
  pointer.visible = on; pointer.change = 1; pointer.scale = 1; pointer.width = 20; pointer.height = 24; pointer.hot_x = 2; pointer.hot_y = 3;
  pointer.x = 300; pointer.y = 200;
  solid(pointer.rgba, 20 * 24, 0x80ffffff);           /* half white: the picture shines through */
}

static struct everything before, after;
static void frame_with_state(EGLSurface s, const char* what) {
  int known;
  read_everything(&before);
  CHECK(ps5_eglSwapBuffers(d, s));
  read_everything(&after);
  int n = compare_everything(&before, &after, &known);
  CHECK(!n);
  CHECK(known > 300);
  if (n) printf("  %s\n", what);
}

static void* dying_thread(void* p) {
  static const EGLint one[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
  CHECK(ps5_eglBindAPI(EGL_OPENGL_API));
  EGLSurface s = ps5_eglCreatePbufferSurface(d, config, one);
  CHECK(ps5_eglMakeCurrent(d, s, s, *(EGLContext*)p));
  egl_thread_ends(); /* what guest_thread_leave() does */
  CHECK(eglGetCurrentContext() == EGL_NO_CONTEXT);
  return NULL;
}
static int debug_calls;
static void APIENTRY on_debug(GLenum a, GLenum b, GLuint id, GLenum c, GLsizei n, const GLchar* text, const void* user) {
  (void)a; (void)b; (void)c; (void)n;
  if (id == 7 && !strcmp(text, "x") && user == &debug_calls) debug_calls++;
}

/* No screen to be had: every swap says so, the program's context goes on, and after a while the program is asked to end. */
static int broken(void) {
  static const EGLint want[] = {EGL_RED_SIZE, 8, EGL_NONE};
  EGLint n;
  pc_fail_screen = 1;
  CHECK(ps5_eglBindAPI(EGL_OPENGL_API) && (d = ps5_eglGetDisplay(NULL)) && ps5_eglInitialize(d, NULL, NULL) && ps5_eglChooseConfig(d, want, &config, 1, &n));
  EGLSurface s = ps5_eglCreateWindowSurface(d, config, 0x400001, NULL);
  EGLContext c = context(EGL_NO_CONTEXT);
  CHECK(ps5_eglMakeCurrent(d, s, s, c));
  for (int i = 0; i < 40; ++i) {
    CHECK(!ps5_eglSwapBuffers(d, s) && ps5_eglGetError() != EGL_SUCCESS);
    CHECK(eglGetCurrentContext() == c && glGetError() == 0);
  }
  CHECK(quits == 1 && frames == 0);
  printf("%s egl without a screen\n", bad ? "FAIL" : "ok  ");
  return bad != 0;
}

int main(int argc, char** argv) {
  static const EGLint want[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 0, EGL_NONE};
  pc_later = argc > 1 && !strcmp(argv[1], "later");
  int direct = argc > 1 && !pc_later, w = 0, h = 0;
  EGLint n = 0;
  if (direct && !strcmp(argv[1], "broken")) return broken();
  if (direct) pc_direct = "1";

  /* display and configurations */
  CHECK(ps5_eglGetError() == EGL_SUCCESS);
  CHECK(!strcmp(ps5_eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS), "EGL_EXT_client_extensions EGL_KHR_client_get_all_proc_addresses"));
  FAILS(ps5_eglQueryString(EGL_NO_DISPLAY, EGL_VENDOR), EGL_BAD_DISPLAY);
  FAILS(ps5_eglInitialize(EGL_NO_DISPLAY, NULL, NULL), EGL_BAD_DISPLAY);
  CHECK(ps5_eglGetDisplay((void*)0x9999) == EGL_NO_DISPLAY);
  CHECK(ps5_eglGetDisplay((void*)0x1234) == (d = ps5_eglGetDisplay(NULL)) && d);
  FAILS(ps5_eglGetConfigs(d, NULL, 0, &n), EGL_NOT_INITIALIZED);
  CHECK(ps5_eglBindAPI(EGL_OPENGL_API));
  CHECK(ps5_eglInitialize(d, &w, &h) && w == 1);
  CHECK(pc_width == 1920 && pc_height == 1080 && pc_hz == 120);
  CHECK(ps5_eglGetConfigs(d, NULL, 0, &n) && n > 0);
  CHECK(ps5_eglChooseConfig(d, want, &config, 1, &n) && n == 1);
  FAILS(ps5_eglChooseConfig(d, want, &config, 1, NULL), EGL_BAD_PARAMETER);

  /* surfaces and contexts: errors */
  FAILS(ps5_eglCreateWindowSurface(d, config, 0x55, NULL), EGL_BAD_NATIVE_WINDOW);
  EGLSurface s = ps5_eglCreateWindowSurface(d, config, 0x400001, NULL);
  CHECK(s != EGL_NO_SURFACE);
  FAILS(ps5_eglCreateWindowSurface(d, config, 0x400001, NULL), EGL_BAD_ALLOC);
  EGLContext c = context(EGL_NO_CONTEXT);
  CHECK(c != EGL_NO_CONTEXT);
  FAILS(ps5_eglMakeCurrent(d, (EGLSurface)0x77, (EGLSurface)0x77, c), EGL_BAD_SURFACE);
  FAILS(ps5_eglSwapInterval(d, 1), EGL_BAD_CONTEXT);
  CHECK(ps5_eglMakeCurrent(d, s, s, c));
  FAILS(ps5_eglSwapBuffers(d, (EGLSurface)0x77), EGL_BAD_SURFACE);
  FAILS(ps5_eglQuerySurface(d, s, 0x1234, &n), EGL_BAD_ATTRIBUTE);
  FAILS(ps5_eglDestroyContext(d, (EGLContext)0x77), EGL_BAD_CONTEXT);
  CHECK(ps5_eglSwapInterval(d, 0) && ps5_eglSwapInterval(d, 1));

  /* a plain frame */
  CHECK(ps5_eglQuerySurface(d, s, EGL_WIDTH, &w) && ps5_eglQuerySurface(d, s, EGL_HEIGHT, &h) && w == 1920 && h == 1080);
  picture(w, h);
  CHECK(ps5_eglSwapBuffers(d, s));
  CHECK(frames == 1 && asked[0] == 1 && asked[1] == 1 && asked_w == 1920 && asked_h == 1080);
  look();
  CHECK(four_colors(0, 0, 1920, 1080));
  CHECK(at(100, 0, 255, 255, 255) && at(100, 1, 255, 0, 0)); /* not one line off, nothing smeared */

  /* with overlays */
  overlays(1);
  picture(w, h);
  CHECK(ps5_eglSwapBuffers(d, s));
  look();
  CHECK(at(700, 400, 255, 0, 255) && at(1099, 400, 255, 0, 255) && at(700, 401, 0x20, 0x40, 0x80) && at(1099, 699, 0x20, 0x40, 0x80));
  CHECK(at(699, 400, 255, 0, 0) && at(1100, 400, 0, 255, 0) && at(800, 399, 255, 0, 0) && at(800, 700, 0, 0, 255));
  CHECK(at(10, 10, 255, 255, 0) && at(89, 39, 255, 255, 0) && at(90, 39, 255, 0, 0));
  CHECK(at(298, 197, 255, 128, 128) && at(317, 220, 255, 128, 128) && at(297, 197, 255, 0, 0) && at(318, 197, 255, 0, 0) && at(298, 196, 255, 0, 0) && at(298, 221, 255, 0, 0));
  /* new pixels only when `change` says so */
  solid(fps_pixels, 80 * 30, 0xff000000);
  layer[PS5_SDL_LAYER_FPS].o.change++;
  picture(w, h);
  CHECK(ps5_eglSwapBuffers(d, s));
  look();
  CHECK(at(20, 20, 0, 0, 0));

  /* the program's state stays, whatever it is */
  frame_with_state(s, "usual state, overlays");
  unusual();
  CHECK(glGetError() == 0);
  frame_with_state(s, "unusual state, overlays");
  look();
  CHECK(at(700, 400, 255, 0, 255)); /* and does not disturb the overlays */
  overlays(0);
  frame_with_state(s, "unusual state, no overlays");
  CHECK(ps5_eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
  CHECK(ps5_eglDestroyContext(d, c));
  c = context(EGL_NO_CONTEXT);
  CHECK(ps5_eglMakeCurrent(d, s, s, c));

  /* the window changes its size: from the next frame on; wide, small, and larger than the screen */
  static const struct { int w, h, x, y, sw, sh; } size[] = {{1280, 720, 0, 0, 1920, 1080}, {3840, 2160, 0, 0, 1920, 1080}, {1000, 1000, 420, 0, 1080, 1080}, {1920, 540, 0, 270, 1920, 540}, {1920, 1080, 0, 0, 1920, 1080}};
  for (size_t i = 0; i < sizeof size / sizeof *size; ++i) {
    win_w = size[i].w; win_h = size[i].h;
    CHECK(ps5_eglSwapBuffers(d, s));
    CHECK(ps5_eglQuerySurface(d, s, EGL_WIDTH, &w) && ps5_eglQuerySurface(d, s, EGL_HEIGHT, &h) && w == win_w && h == win_h);
    overlays(1);
    pointer.x = win_w / 4; pointer.y = win_h / 4;
    picture(w, h);
    CHECK(ps5_eglSwapBuffers(d, s));
    look();
    overlays(0);
    CHECK(at(size[i].x + size[i].sw / 4 + 3, size[i].y + size[i].sh / 4 + 3, 255, 128, 128)); /* pointer at the same place of the picture */
    CHECK(at(size[i].x + size[i].sw / 8, size[i].y + size[i].sh / 3, 255, 0, 0) && at(size[i].x + 3 * size[i].sw / 4, size[i].y + 7 * size[i].sh / 8, 255, 255, 0));
    if (size[i].x) CHECK(at(size[i].x - 2, 500, 0, 0, 0) && at(size[i].x + size[i].sw + 1, 500, 0, 0, 0));
    if (size[i].y) CHECK(at(500, size[i].y - 2, 0, 0, 0));
  }
  CHECK(glGetError() == 0);

  /* a second window is never shown */
  int shown = frames;
  EGLSurface s2 = ps5_eglCreateWindowSurface(d, config, 0x400002, NULL);
  CHECK(s2 && ps5_eglQuerySurface(d, s2, EGL_WIDTH, &w) && w == 320);
  CHECK(ps5_eglMakeCurrent(d, s2, s2, c));
  glClear(GL_COLOR_BUFFER_BIT);
  CHECK(ps5_eglSwapBuffers(d, s2) && frames == shown);
  CHECK(!ps5_eglSwapBuffers(d, s)); /* not the current one */
  CHECK(ps5_eglDestroySurface(d, s2)); /* still current: lives on until it is replaced */
  glClear(GL_COLOR_BUFFER_BIT);
  CHECK(glGetError() == 0);
  CHECK(ps5_eglMakeCurrent(d, s, s, c));
  FAILS(ps5_eglQuerySurface(d, s2, EGL_WIDTH, &w), EGL_BAD_SURFACE);

  /* a thread that ends with its context */
  EGLContext shared = context(c);
  pthread_t t;
  pthread_create(&t, NULL, dying_thread, &shared);
  pthread_join(t, NULL);
  static const EGLint one[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
  EGLSurface p = ps5_eglCreatePbufferSurface(d, config, one);
  CHECK(ps5_eglMakeCurrent(d, p, p, shared)); /* free again */
  CHECK(ps5_eglSwapBuffers(d, p) && frames == shown);
  CHECK(ps5_eglMakeCurrent(d, s, s, c));

  /* names */
  CHECK(!ps5_eglGetProcAddress("glNoSuchFunctionRS3N") && !ps5_eglGetProcAddress("eglNoSuchFunctionRS3N") && !ps5_eglGetProcAddress("malloc") && !ps5_eglGetProcAddress(NULL));
  CHECK(ps5_eglGetProcAddress("glDrawElements") == eglGetProcAddress("glDrawElements"));
  CHECK(ps5_eglGetProcAddress("eglSwapBuffers") == (function)ps5_eglSwapBuffers);
  static const char* const all[] = {"eglGetCurrentDisplay", "eglGetCurrentContext", "eglGetCurrentSurface", "eglQueryAPI", "eglGetConfigAttrib", "eglQueryContext",
    "eglWaitClient", "eglWaitGL", "eglWaitNative", "eglReleaseThread", "eglSurfaceAttrib", "eglBindTexImage", "eglReleaseTexImage", "eglCopyBuffers", "eglCreatePixmapSurface", "eglCreatePbufferFromClientBuffer"};
  for (size_t i = 0; i < sizeof all / sizeof *all; ++i) if (!ps5_eglGetProcAddress(all[i])) { printf("no %s\n", all[i]); CHECK(!"EGL 1.4 is complete"); }
  CHECK(!pc_stubs);
  pc_debug = 1;
  for (int i = 0; i < 21; ++i) CHECK(ps5_eglGetProcAddress("glDrawArrays") && ps5_eglGetProcAddress("glClear"));
  CHECK(pc_stubs == 2); /* one stub per name, however often it is asked for */
  pc_debug = 0;

  /* callbacks from the driver */
  ((PFNGLDEBUGMESSAGECALLBACKPROC)ps5_eglGetProcAddress("glDebugMessageCallback"))(on_debug, &debug_calls);
  glEnable(GL_DEBUG_OUTPUT);
  glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
  glDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 7, GL_DEBUG_SEVERITY_HIGH, -1, "x");
  CHECK(debug_calls == 1 && pc_entered == 1);

  /* the end, and once more as the client does it */
  CHECK(ps5_eglTerminate(d));
  FAILS(ps5_eglSwapBuffers(d, s), EGL_NOT_INITIALIZED);
  CHECK(ps5_eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
  CHECK(ps5_eglInitialize(d, NULL, NULL));
  FAILS(ps5_eglQuerySurface(d, s, EGL_WIDTH, &w), EGL_BAD_SURFACE);
  FAILS(ps5_eglDestroyContext(d, c), EGL_BAD_CONTEXT);
  s = ps5_eglCreateWindowSurface(d, config, 0x400001, NULL);
  c = context(EGL_NO_CONTEXT);
  CHECK(ps5_eglMakeCurrent(d, s, s, c));
  picture(1920, 1080);
  CHECK(ps5_eglSwapBuffers(d, s));
  look();
  CHECK(four_colors(0, 0, 1920, 1080));

  CHECK(pc_later ? pc_laters > 5 : !pc_laters);
  printf("%s egl layer%s (state, picture, sizes, names, errors)\n", bad ? "FAIL" : "ok  ", direct ? ", directly to the screen" : "");
  return bad != 0;
}
