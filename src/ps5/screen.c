// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "egl_local.h"
#include "screen.h"
#include "sdl_console.h"
#include "sdl_menu.h"

static struct { EGLDisplay d; EGLSurface s; GLuint texture, frame; int open; unsigned w, h; uint32_t* pixels; } g;
static uint32_t g_pressed, g_held = ~0u; /* what is held when a page comes is no press */
static int g_stick;

int screen_open(void) {
  static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE}, core[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE};
  EGLConfig c;
  EGLint n = 0;
  if (g.open) return 0;
  con_input_open();
  g.d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  egl_host_mode(g.d, 1920, 1080, 60);
  if (!eglInitialize(g.d, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API) || !eglChooseConfig(g.d, want, &c, 1, &n) || n < 1) goto bad;
  g.s = egl_host_screen(g.d, c, 1920, 1080);
  EGLContext x = eglCreateContext(g.d, c, EGL_NO_CONTEXT, core);
  if (g.s == EGL_NO_SURFACE || x == EGL_NO_CONTEXT || !eglMakeCurrent(g.d, g.s, g.s, x)) goto bad;
  game_menu_page_size(&g.w, &g.h);
  if (!(g.pixels = calloc((size_t)g.w * g.h, 4))) goto bad;
  glGenTextures(1, &g.texture);
  glBindTexture(GL_TEXTURE_2D, g.texture);
  glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, (GLsizei)g.w, (GLsizei)g.h);
  glGenFramebuffers(1, &g.frame);
  glBindFramebuffer(GL_READ_FRAMEBUFFER, g.frame);
  glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, g.texture, 0);
  if (glCheckFramebufferStatus(GL_READ_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) goto bad;
  g.open = 1;
  return 0;
bad:
  core_log_sync("screen: no picture, error %#x", (unsigned)eglGetError());
  return -1;
}
void screen_page(const struct page* p) {
  if (!g.open) return;
  game_menu_render_page(p->title, p->line, p->lines, p->choice, p->footer, g.w, g.h, g.pixels);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, (GLsizei)g.w, (GLsizei)g.h, GL_RGBA, GL_UNSIGNED_BYTE, g.pixels);
}
static void on_input(const struct input_event* e, void* unused) {
  (void)unused;
  if (e->kind == INPUT_KEY && e->down) /* Enter, Esc, up, down */
    g_pressed |= e->code == 0x28 || e->code == 0x58 ? PAD_CROSS : e->code == 0x29 ? PAD_CIRCLE : e->code == 0x52 ? PAD_UP : e->code == 0x51 ? PAD_DOWN : 0;
  if (e->kind != INPUT_PAD) return;
  if (!e->connected || e->code & PAD_INTERCEPTED) { g_held = ~0u; return; }
  int stick = e->ly < 56 ? -1 : e->ly > 200 ? 1 : 0;
  if (stick != g_stick) g_pressed |= stick < 0 ? PAD_UP : stick > 0 ? PAD_DOWN : 0;
  g_stick = stick;
  g_pressed |= e->code & ~g_held;
  g_held = e->code;
}
void screen_draw(void) {
  con_input_poll(on_input, NULL);
  if (!g.open) { usleep(16000); return; }
  GLint x = (1920 - (GLint)g.w) / 2, y = (1080 - (GLint)g.h) / 2;
  glClearColor(0.03f, 0.04f, 0.05f, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  glBlitFramebuffer(0, 0, (GLint)g.w, (GLint)g.h, x, y + (GLint)g.h, x + (GLint)g.w, y, GL_COLOR_BUFFER_BIT, GL_NEAREST); /* row 0 at the top */
  eglSwapBuffers(g.d, g.s);
}
unsigned screen_ask(struct page* p) {
  screen_page(p);
  g_pressed = 0;
  g_held = ~0u;
  for (;;) {
    screen_draw();
    unsigned now = g_pressed;
    g_pressed = 0;
    if (now & PAD_CROSS) return PAD_CROSS;
    if (now & PAD_CIRCLE) return PAD_CIRCLE;
    if (p->choice < 0 || !(now & (PAD_UP | PAD_DOWN))) continue;
    p->choice = (p->choice + (now & PAD_UP ? p->lines - 1 : 1)) % p->lines;
    screen_page(p);
  }
}
