// SPDX-License-Identifier: GPL-3.0-or-later
/* OpenGL as the client uses it: a short-lived test window, then a window context on a thread of its own and worker
 * contexts that make textures, buffers and programs for it. Prints PASS or FAIL per check, then shows a moving picture
 * for 20 seconds in which menu and pointer can be tried. With an argument: only 60 frames, and it also runs where SDL has
 * no X11 window (the PC checks), then with an off-screen surface instead.
 * On the screen: corners red (top left), green (top right), blue (bottom left), white (bottom right). */
#define _GNU_SOURCE
#define GL_GLEXT_PROTOTYPES 1
#define SDL_VIDEO_DRIVER_X11 1
#include <SDL.h>
#include <SDL_syswm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define WORKERS 4
#define SIDE 64

static int passed, failed, quick, offscreen;
static void check(int good, const char* what) {
  __atomic_add_fetch(good ? &passed : &failed, 1, __ATOMIC_RELAXED);
  printf("%s %s\n", good ? "PASS" : "FAIL", what);
  fflush(stdout);
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }

/* The functions the client also gets this way; the others here are its direct imports. */
#define FUNCTIONS(F) F(GenBuffers, GENBUFFERS) F(BindBuffer, BINDBUFFER) F(BufferData, BUFFERDATA) F(BufferStorage, BUFFERSTORAGE) \
  F(MapBufferRange, MAPBUFFERRANGE) F(UnmapBuffer, UNMAPBUFFER) F(DeleteBuffers, DELETEBUFFERS) F(BindBufferBase, BINDBUFFERBASE) \
  F(CreateShader, CREATESHADER) F(ShaderSource, SHADERSOURCE) F(CompileShader, COMPILESHADER) F(GetShaderiv, GETSHADERIV) \
  F(CreateProgram, CREATEPROGRAM) F(AttachShader, ATTACHSHADER) F(LinkProgram, LINKPROGRAM) F(GetProgramiv, GETPROGRAMIV) \
  F(UseProgram, USEPROGRAM) F(DeleteProgram, DELETEPROGRAM) F(GetUniformLocation, GETUNIFORMLOCATION) F(Uniform4f, UNIFORM4F) \
  F(Uniform1i, UNIFORM1I) F(GenVertexArrays, GENVERTEXARRAYS) F(BindVertexArray, BINDVERTEXARRAY) \
  F(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY) F(VertexAttribPointer, VERTEXATTRIBPOINTER) F(ActiveTexture, ACTIVETEXTURE) \
  F(TexStorage2D, TEXSTORAGE2D) F(FenceSync, FENCESYNC) F(WaitSync, WAITSYNC) F(ClientWaitSync, CLIENTWAITSYNC) \
  F(DeleteSync, DELETESYNC) F(GenFramebuffers, GENFRAMEBUFFERS) F(BindFramebuffer, BINDFRAMEBUFFER) \
  F(FramebufferTexture2D, FRAMEBUFFERTEXTURE2D) F(CheckFramebufferStatus, CHECKFRAMEBUFFERSTATUS) F(BlitFramebuffer, BLITFRAMEBUFFER) \
  F(DebugMessageCallback, DEBUGMESSAGECALLBACK) F(DebugMessageInsert, DEBUGMESSAGEINSERT) F(ClipControl, CLIPCONTROL) \
  F(GenSamplers, GENSAMPLERS) F(BindSampler, BINDSAMPLER) F(GetStringi, GETSTRINGI)
#define F(n, N) static PFNGL##N##PROC p##n;
FUNCTIONS(F)
#undef F
static int load(void) {
  int missing = 0;
#define F(n, N) p##n = (PFNGL##N##PROC)eglGetProcAddress("gl" #n); if (!p##n) { printf("no gl" #n "\n"); missing++; }
  FUNCTIONS(F)
#undef F
  return !missing;
}

/* ---- EGL as the client does it ---- */
static EGLDisplay display;
static EGLConfig config;
static SDL_Window* window;

static int open_egl(void) {
  static const EGLint want[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 0, EGL_NONE};
  static const EGLint bare[] = {EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 0,
                                EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE};
  EGLint major, minor, n = 0;
  EGLConfig all[64];
  if (!eglBindAPI(EGL_OPENGL_API)) return 0;
  display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  if (!display || !eglInitialize(display, &major, &minor)) return 0;
  if (!eglGetConfigs(display, all, 64, &n) || n < 1) return 0;
  EGLConfig c;
  if (!eglChooseConfig(display, offscreen ? bare : want, &c, 1, &n) || n != 1) return 0;
  config = c;
  return 1;
}
static EGLContext new_context(EGLContext share) {
  static const EGLint a[] = {EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 6, EGL_CONTEXT_OPENGL_PROFILE_MASK, EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE};
  return eglCreateContext(display, config, share, a);
}
static EGLSurface small_surface(void) { static const EGLint a[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE}; return eglCreatePbufferSurface(display, config, a); }
static EGLSurface window_surface(void) {
  if (offscreen) {
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    EGLint a[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
    return eglCreatePbufferSurface(display, config, a);
  }
  SDL_SysWMinfo info;
  SDL_VERSION(&info.version);
  return SDL_GetWindowWMInfo(window, &info) ? eglCreateWindowSurface(display, config, (EGLNativeWindowType)info.info.x11.window, NULL) : EGL_NO_SURFACE;
}

/* ---- drawing ---- */
static GLuint program_from(const char* fragment) {
  static const char* vertex = "#version 330 core\nlayout(location = 0) in vec2 place; uniform vec4 box; out vec2 at;\n"
                              "void main() { at = place; gl_Position = vec4(box.xy + place * box.zw, 0, 1); }\n";
  GLint ok = 0;
  GLuint p = pCreateProgram(), v = pCreateShader(GL_VERTEX_SHADER), f = pCreateShader(GL_FRAGMENT_SHADER);
  pShaderSource(v, 1, &vertex, NULL);
  pShaderSource(f, 1, &fragment, NULL);
  pCompileShader(v);
  pCompileShader(f);
  pAttachShader(p, v);
  pAttachShader(p, f);
  pLinkProgram(p);
  pGetProgramiv(p, GL_LINK_STATUS, &ok);
  return ok ? p : 0;
}
static GLuint make_quad_array(GLuint buffer) { /* arrays are not shared between contexts */
  GLuint a;
  pGenVertexArrays(1, &a);
  pBindVertexArray(a);
  pBindBuffer(GL_ARRAY_BUFFER, buffer);
  pVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, NULL);
  pEnableVertexAttribArray(0);
  return a;
}
static const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
static void box(GLuint program, float x, float y, float w, float h) { pUniform4f(pGetUniformLocation(program, "box"), x, y, w, h); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
static int close_to(const GLubyte* p, int r, int g, int b) { return abs(p[0] - r) < 4 && abs(p[1] - g) < 4 && abs(p[2] - b) < 4; }
static int pixel_is(int x, int y, int r, int g, int b) {
  GLubyte p[4] = {1, 2, 3, 4};
  glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, p);
  if (!close_to(p, r, g, b)) printf("  pixel %d,%d is %d %d %d, expected %d %d %d\n", x, y, p[0], p[1], p[2], r, g, b);
  return close_to(p, r, g, b);
}

/* ---- workers: each makes a texture, a buffer and a program for every round ---- */
struct gift { GLuint texture, buffer, program; GLsync ready; int color[3]; int full; };
static struct worker { pthread_t thread; EGLContext context; struct gift gift; int number, rounds, bad; } workers[WORKERS];
static volatile int stop;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static EGLContext root;

static void* worker(void* p) {
  struct worker* w = p;
  EGLSurface s = EGL_NO_SURFACE;
  pthread_mutex_lock(&lock); /* the client also makes its contexts one after the other */
  int ok = open_egl() && (s = small_surface()) && (w->context = new_context(root)) && eglMakeCurrent(display, s, s, w->context);
  pthread_mutex_unlock(&lock);
  for (int round = 0; ok; ++round) {
    struct gift g = {.color = {40 + 50 * w->number, 30 + round * 37 % 200, 250 - round * 23 % 200}, .full = 1};
    GLuint upload;
    /* the texture, through a mapped buffer */
    pGenBuffers(1, &upload);
    pBindBuffer(GL_PIXEL_UNPACK_BUFFER, upload);
    pBufferData(GL_PIXEL_UNPACK_BUFFER, SIDE * SIDE * 4, NULL, GL_STREAM_DRAW);
    GLubyte* m = pMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, SIDE * SIDE * 4, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
    if (!m) { w->bad++; break; }
    for (int i = 0; i < SIDE * SIDE; ++i) for (int k = 0; k < 4; ++k) m[4 * i + k] = k == 3 ? 255 : (GLubyte)(i % SIDE < SIDE / 2 ? g.color[k] : 255 - g.color[k]);
    pUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    glGenTextures(1, &g.texture);
    glBindTexture(GL_TEXTURE_2D, g.texture);
    pTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SIDE, SIDE);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, SIDE, SIDE, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    pBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    pDeleteBuffers(1, &upload);
    /* the buffer with the corners, as unchangeable storage like the client's */
    pGenBuffers(1, &g.buffer);
    pBindBuffer(GL_ARRAY_BUFFER, g.buffer);
    pBufferStorage(GL_ARRAY_BUFFER, sizeof quad, quad, 0);
    if (round < 4) {
      char text[300];
      snprintf(text, sizeof text, "#version 330 core\nuniform sampler2D image; in vec2 at; out vec4 color;\nvoid main() { color = texture(image, at) * vec4(1, 1, %d.0 / 4.0, 1); }\n", 4 - round);
      g.program = program_from(text);
      if (!g.program) w->bad++;
    }
    g.ready = pFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    glFlush();
    if (glGetError()) w->bad++;
    pthread_mutex_lock(&lock);
    while (w->gift.full && !stop) pthread_cond_wait(&changed, &lock);
    int end = stop;
    if (!end) { w->gift = g; w->rounds++; pthread_cond_broadcast(&changed); }
    pthread_mutex_unlock(&lock);
    if (end) break;
  }
  if (!ok) { w->bad++; printf("worker %d has no context, EGL error 0x%04x\n", w->number, eglGetError()); }
  return NULL; /* with its context still current, on purpose */
}

static int take(struct worker* w, struct gift* g, int wait) {
  double end = now() + 20000;
  pthread_mutex_lock(&lock);
  while (wait && !w->gift.full && !w->bad && now() < end) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec++; pthread_cond_timedwait(&changed, &lock, &t); }
  *g = w->gift;
  w->gift.full = 0;
  pthread_cond_broadcast(&changed);
  pthread_mutex_unlock(&lock);
  if (g->full) { pWaitSync(g->ready, 0, GL_TIMEOUT_IGNORED); pDeleteSync(g->ready); }
  return g->full;
}

/* ---- the window's thread ---- */
struct seen { int calls; const void* text_seen; };
static void APIENTRY on_debug(GLenum source, GLenum type, GLuint id, GLenum severity, GLsizei length, const GLchar* text, const void* user) {
  (void)source; (void)type; (void)severity; (void)length;
  struct seen* s = (struct seen*)user;
  if (id == 4711 && !strcmp(text, "hello")) s->calls++;
}

/* Everything an overlay could disturb. */
static int state(GLint* v, int max) {
  static const GLenum names[] = {GL_CURRENT_PROGRAM, GL_VERTEX_ARRAY_BINDING, GL_ARRAY_BUFFER_BINDING, GL_PIXEL_UNPACK_BUFFER_BINDING, GL_ACTIVE_TEXTURE, GL_TEXTURE_BINDING_2D,
    GL_SAMPLER_BINDING, GL_DRAW_FRAMEBUFFER_BINDING, GL_READ_FRAMEBUFFER_BINDING, GL_DRAW_BUFFER, GL_READ_BUFFER, GL_VIEWPORT, GL_SCISSOR_BOX, GL_COLOR_WRITEMASK, GL_COLOR_CLEAR_VALUE,
    GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB, GL_DEPTH_FUNC, GL_DEPTH_WRITEMASK, GL_CULL_FACE_MODE, GL_FRONT_FACE, GL_CLIP_ORIGIN,
    GL_CLIP_DEPTH_MODE, GL_UNPACK_ALIGNMENT, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS, GL_POLYGON_MODE, GL_STENCIL_WRITEMASK};
  static const GLenum caps[] = {GL_BLEND, GL_DEPTH_TEST, GL_STENCIL_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_FRAMEBUFFER_SRGB, GL_DITHER, GL_RASTERIZER_DISCARD, GL_PRIMITIVE_RESTART, GL_DEPTH_CLAMP, GL_COLOR_LOGIC_OP};
  int n = 0;
  memset(v, 0, sizeof *v * (size_t)max);
  for (size_t i = 0; i < sizeof names / sizeof *names; ++i, n += 4) glGetIntegerv(names[i], v + n);
  for (size_t i = 0; i < sizeof caps / sizeof *caps; ++i) { glGetIntegerv(caps[i], v + n); n++; }
  return n;
}
static void odd_state(int on, GLuint sampler) {
  static const GLenum caps[] = {GL_SCISSOR_TEST, GL_CULL_FACE, GL_FRAMEBUFFER_SRGB, GL_STENCIL_TEST, GL_DEPTH_TEST};
  for (size_t i = 0; i < sizeof caps / sizeof *caps; ++i) if (on) glEnable(caps[i]); else glDisable(caps[i]);
  glColorMask(!on, 1, !on, 1);
  if (on) glScissor(3, 5, 7, 9); else glScissor(0, 0, 4096, 4096);
  pClipControl(on ? GL_UPPER_LEFT : GL_LOWER_LEFT, on ? GL_ZERO_TO_ONE : GL_NEGATIVE_ONE_TO_ONE);
  pActiveTexture(on ? GL_TEXTURE0 : GL_TEXTURE0);
  pBindSampler(0, on ? sampler : 0);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, on ? 77 : 0);
  glCullFace(on ? GL_FRONT_AND_BACK : GL_BACK);
}

static int width, height;
static void picture(GLuint plain, GLuint texture, GLuint textured, double t) {
  float turn = (float)(t / 4000 - (int)(t / 4000));
  glViewport(0, 0, width, height);
  glClearColor(0.1f, 0.12f, 0.2f, 1);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
  pUseProgram(textured);
  glBindTexture(GL_TEXTURE_2D, texture);
  for (int i = 0; i < 12; ++i) { float x = turn * 2 + (float)i / 6; box(textured, (x > 2 ? x - 2 : x) - 1, -0.5f + 0.08f * (float)(i % 6), 0.14f, 0.25f); }
  pUseProgram(plain);
  GLint color = pGetUniformLocation(plain, "tint");
  static const float corners[4][5] = {{-1, 0.9f, 1, 0, 0}, {0.9f, 0.9f, 0, 1, 0}, {-1, -1, 0, 0, 1}, {0.9f, -1, 1, 1, 1}};
  for (int i = 0; i < 4; ++i) { pUniform4f(color, corners[i][2], corners[i][3], corners[i][4], 1); box(plain, corners[i][0], corners[i][1], 0.1f, 0.1f); }
}
static int corners_right(void) {
  int a = pixel_is(2, height - 3, 255, 0, 0), b = pixel_is(width - 3, height - 3, 0, 255, 0), c = pixel_is(2, 2, 0, 0, 255), d = pixel_is(width - 3, 2, 255, 255, 255);
  return a && b && c && d;
}

static volatile int window_width, window_height, quit_asked, finished;

static void* render(void* unused) {
  (void)unused;
  EGLSurface s = EGL_NO_SURFACE;
  EGLContext c = EGL_NO_CONTEXT;
  int ok = open_egl() && (s = window_surface()) && (c = new_context(root)) && eglMakeCurrent(display, s, s, c);
  check(ok, "window surface and context on the drawing thread");
  if (!ok) { printf("  EGL error 0x%04x\n", eglGetError()); finished = 1; return NULL; }
  eglQuerySurface(display, s, EGL_WIDTH, &width);
  eglQuerySurface(display, s, EGL_HEIGHT, &height);
  printf("surface %d x %d, window %d x %d\n", width, height, window_width, window_height);
  check(width == window_width && height == window_height, "the surface has the window's size");
  check(eglSwapInterval(display, 1), "swap interval 1");

  GLuint buffer, array, target, frame, sampler;
  pGenBuffers(1, &buffer);
  pBindBuffer(GL_ARRAY_BUFFER, buffer);
  pBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
  array = make_quad_array(buffer);
  GLuint plain = program_from("#version 330 core\nuniform vec4 tint; out vec4 color; in vec2 at;\nvoid main() { color = tint; }\n");
  check(plain != 0, "a program made here");

  /* what the workers make */
  struct gift g, last = {0};
  int wrong = 0, count = 0;
  GLuint programs[WORKERS][4] = {{0}};
  glGenTextures(1, &target);
  glBindTexture(GL_TEXTURE_2D, target);
  pTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, SIDE, SIDE);
  pGenFramebuffers(1, &frame);
  pBindFramebuffer(GL_FRAMEBUFFER, frame);
  pFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
  check(pCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE, "a framebuffer object");
  for (int round = 0; round < 8; ++round) for (int i = 0; i < WORKERS; ++i) {
    if (!take(&workers[i], &g, 1)) { wrong++; continue; }
    if (g.program) programs[i][round] = g.program;
    GLuint p = programs[i][round % 4], a = make_quad_array(g.buffer);
    int blue = 4 - round % 4;
    glViewport(0, 0, SIDE, SIDE);
    glClear(GL_COLOR_BUFFER_BIT);
    pUseProgram(p);
    pActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g.texture);
    box(p, -1, -1, 2, 2);
    wrong += !pixel_is(5, 5, g.color[0], g.color[1], g.color[2] * blue / 4) || !pixel_is(SIDE - 5, SIDE - 5, 255 - g.color[0], 255 - g.color[1], (255 - g.color[2]) * blue / 4);
    count++;
    pDeleteBuffers(1, &g.buffer);
    (void)a;
    if (last.texture) glDeleteTextures(1, &last.texture);
    last = g;
  }
  printf("  %d of %d\n", count - wrong, 8 * WORKERS);
  check(!wrong, "textures, buffers and programs of the workers, handed over with syncs");

  /* the window's own framebuffer */
  pBindFramebuffer(GL_FRAMEBUFFER, 0);
  pBindVertexArray(array);
  picture(plain, last.texture, programs[0][0], 0);
  check(corners_right(), "drawing into the window");
  pBindFramebuffer(GL_READ_FRAMEBUFFER, frame);
  pBlitFramebuffer(0, 0, SIDE, SIDE, width / 2, height - 200, width / 2 + 100, height - 100, GL_COLOR_BUFFER_BIT, GL_NEAREST);
  pBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
  check(pixel_is(width / 2 + 10, height - 190, last.color[0], last.color[1], last.color[2] / 4), "a copy from a framebuffer object to the window");

  /* swaps must not change anything */
  GLint before[200], after[200];
  pGenSamplers(1, &sampler);
  odd_state(1, sampler);
  int n = state(before, 200), same = 1;
  for (int i = 0; i < 5; ++i) same &= eglSwapBuffers(display, s) == EGL_TRUE;
  check(same, "swaps");
  state(after, 200);
  for (int i = 0; i < n; ++i) if (before[i] != after[i]) { same = 0; printf("  state value %d was %d, is %d\n", i, before[i], after[i]); }
  check(same, "no OpenGL state changed by the swaps");
  odd_state(0, 0);
  check(glGetError() == GL_NO_ERROR, "no OpenGL error so far");

  struct seen seen = {0, NULL};
  glEnable(GL_DEBUG_OUTPUT);
  glEnable(GL_DEBUG_OUTPUT_SYNCHRONOUS);
  pDebugMessageCallback(on_debug, &seen);
  pDebugMessageInsert(GL_DEBUG_SOURCE_APPLICATION, GL_DEBUG_TYPE_MARKER, 4711, GL_DEBUG_SEVERITY_HIGH, -1, "hello");
  check(seen.calls == 1, "the OpenGL debug callback");
  glDisable(GL_DEBUG_OUTPUT);

  /* the moving picture */
  double start = now(), old = start, longest = 0;
  int frames = 0, wrong_size = 0, bad_swaps = 0, new_textures = 0;
  while (!quit_asked && (quick ? frames < 60 : now() - start < 20000)) {
    for (int i = 0; i < WORKERS; ++i) if (frames % 8 == 2 * i && take(&workers[i], &g, 0)) {
      new_textures++;
      pDeleteBuffers(1, &g.buffer);
      if (g.program) pDeleteProgram(g.program);
      glDeleteTextures(1, &last.texture);
      last = g;
    }
    picture(plain, last.texture, programs[0][0], now() - start);
    if (frames % 60 == 59 && !corners_right()) bad_swaps++;
    if (!eglSwapBuffers(display, s)) bad_swaps++;
    int w = 0, h = 0;
    eglQuerySurface(display, s, EGL_WIDTH, &w);
    eglQuerySurface(display, s, EGL_HEIGHT, &h);
    if (w != width || h != height) { printf("the surface is now %d x %d\n", w, h); fflush(stdout); width = w; height = h; }
    wrong_size = w != window_width || h != window_height ? wrong_size + 1 : 0;
    double t = now();
    if (frames > 5 && t - old > longest) longest = t - old;
    old = t;
    frames++;
  }
  printf("%d frames, %.1f per second, longest %.1f ms, %d new textures meanwhile\n", frames, frames * 1000 / (now() - start), longest, new_textures);
  check(!bad_swaps, "every frame shown, corners right");
  check(wrong_size < 10, "the surface followed the window");
  check(new_textures > 0, "workers went on during the picture");
  check(glGetError() == GL_NO_ERROR, "no OpenGL error");
  check(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) && eglDestroySurface(display, s) && eglDestroyContext(display, c), "surface and context destroyed");
  finished = 1;
  return NULL;
}

/* What the client does first, on the main thread. */
static void test_window(void) {
  EGLSurface s = EGL_NO_SURFACE;
  EGLContext c = EGL_NO_CONTEXT;
  const char* e = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
  check(e && strstr(e, "EGL_KHR_client_get_all_proc_addresses"), "eglQueryString without a display");
  int ok = open_egl() && (s = window_surface()) && (c = new_context(EGL_NO_CONTEXT)) && eglMakeCurrent(display, s, s, c);
  check(ok, "test window with an OpenGL 4.6 core context");
  if (!ok) { printf("  EGL error 0x%04x\n", eglGetError()); return; }
  check(load(), "all functions found");
  check((offscreen || !eglGetProcAddress("glNoSuchFunctionRS3N")) && /* the PC's libEGL invents gl names */
        !eglGetProcAddress("eglNoSuchFunctionRS3N"), "unknown names give NULL");
  printf("OpenGL %s, %s\n", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
  GLint major = 0, minor = 0;
  glGetIntegerv(GL_MAJOR_VERSION, &major);
  glGetIntegerv(GL_MINOR_VERSION, &minor);
  check(major * 10 + minor >= 46 || quick, "version 4.6");
  glClearColor(1, 0.5f, 0, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  check(pixel_is(10, 10, 255, 128, 0), "clearing the window");
  check(eglSwapBuffers(display, s) && eglSwapBuffers(display, s) && eglSwapInterval(display, 0), "two swaps");
  check(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) && eglDestroySurface(display, s) && eglDestroyContext(display, c) && eglTerminate(display), "test window closed");
}

int main(int argc, char** argv) {
  (void)argv;
  quick = argc > 1;
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) { puts("FAIL SDL_Init"); return 1; }
  window = SDL_CreateWindow("egl_scene", 0, 0, 1280, 720, SDL_WINDOW_RESIZABLE);
  SDL_SysWMinfo info;
  SDL_VERSION(&info.version);
  offscreen = quick && (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_X11);
  if (offscreen) puts("no X11 window: off-screen surfaces instead");
  int w, h;
  SDL_GetWindowSize(window, &w, &h);
  window_width = w; window_height = h;
  test_window();

  EGLSurface s = EGL_NO_SURFACE;
  int ok = open_egl() && (s = small_surface()) && (root = new_context(EGL_NO_CONTEXT)) && eglMakeCurrent(display, s, s, root) && load();
  check(ok, "started again after eglTerminate");
  if (ok) {
    pthread_t drawing;
    for (int i = 0; i < WORKERS; ++i) { workers[i].number = i; pthread_create(&workers[i].thread, NULL, worker, &workers[i]); }
    pthread_create(&drawing, NULL, render, NULL);
    while (!finished) {
      SDL_Event e;
      while (SDL_PollEvent(&e)) if (e.type == SDL_QUIT) quit_asked = 1;
      SDL_GetWindowSize(window, &w, &h);
      window_width = w; window_height = h;
      usleep(4000);
    }
    pthread_join(drawing, NULL);
    pthread_mutex_lock(&lock);
    stop = 1;
    pthread_cond_broadcast(&changed);
    pthread_mutex_unlock(&lock);
    int bad = 0, destroyed = 1;
    for (int i = 0; i < WORKERS; ++i) { pthread_join(workers[i].thread, NULL); bad += workers[i].bad; destroyed &= eglDestroyContext(display, workers[i].context); }
    check(!bad, "no errors in the workers");
    check(destroyed, "contexts of ended threads destroyed");
    check(eglMakeCurrent(display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT) && eglDestroyContext(display, root) && eglTerminate(display), "closed");
  }
  SDL_DestroyWindow(window);
  SDL_Quit();
  printf("%d passed, %d failed\n", passed, failed);
  return failed != 0;
}
