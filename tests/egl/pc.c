// SPDX-License-Identifier: GPL-3.0-or-later
/* The platform of the EGL layer on the PC: Mesa's software driver without a window; an off-screen surface is the screen. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pc.h"

EGLSurface pc_screen;
int pc_width, pc_height, pc_hz, pc_entered, pc_debug, pc_stubs, pc_fail_screen;
const char* pc_direct;

const EGLint egl_host_attributes[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
void egl_host_mode(EGLDisplay d, int w, int h, int hz) { (void)d; pc_width = w; pc_height = h; pc_hz = hz; }
EGLSurface egl_host_screen(EGLDisplay d, EGLConfig c, int w, int h) {
  const EGLint a[] = {EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE};
  return pc_screen = pc_fail_screen ? EGL_NO_SURFACE : eglCreatePbufferSurface(d, c, a);
}
int egl_host_hz(EGLDisplay d) { (void)d; return pc_hz; }
/* The PC's libEGL invents functions for unknown names. */
int egl_host_has_gl(const char* name) { return !strstr(name, "NoSuch"); }
void egl_host_memory(void) {}
void egl_host_times(int frames) { (void)frames; }
struct guest_thread* core_draw_thread;
void egl_host_settings(void) {}
void egl_host_gl_thread(void) {}
/* The second thread of the PC is the same one: what is asked for runs at once, in the order the console has. */
int pc_later, pc_laters;
static struct { EGLDisplay d; EGLSurface draw, read; EGLContext x; } lender;
int egl_host_later(void (*run)(void*), void* data) { if (!pc_later) return 0; ++pc_laters; run(data); return 1; }
int egl_host_borrow(EGLSurface draw, EGLSurface read, EGLContext x) {
  lender.d = eglGetCurrentDisplay(); lender.x = eglGetCurrentContext();
  lender.draw = eglGetCurrentSurface(EGL_DRAW); lender.read = eglGetCurrentSurface(EGL_READ);
  return eglMakeCurrent(lender.d, draw, read, x);
}
int egl_host_show(int interval) { (void)interval; return eglSwapBuffers(lender.d, eglGetCurrentSurface(EGL_DRAW)); }
int egl_host_give_back(void) { return eglMakeCurrent(lender.d, lender.draw, lender.read, lender.x); }
EGLContext egl_host_plain_context(EGLDisplay d, EGLConfig c, const EGLint* attributes) { return eglCreateContext(d, c, EGL_NO_CONTEXT, attributes); }
void egl_host_try(void) {}
void egl_host_save_shader(unsigned program, unsigned type, const char* text, size_t size) { (void)program; (void)type; (void)text; (void)size; }

void core_log(const char* f, ...) { if (getenv("SHOW")) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); } }
void core_log_sync(const char* f, ...) { if (getenv("SHOW")) { va_list a; va_start(a, f); vfprintf(stderr, f, a); fputc('\n', stderr); va_end(a); } }
_Noreturn void core_die(const char* f, ...) { va_list a; va_start(a, f); vprintf(f, a); puts(""); va_end(a); exit(1); }
const char* core_getenv(const char* name) { return strcmp(name, "RS3N_DIRECT") ? NULL : pc_direct; }
unsigned core_frames;
int core_debug(void) { return pc_debug; }
void* core_stub(const char* name, void* f) { (void)name; pc_stubs++; return f; }
/* A stand-in for the import table: only two names. */
EGLBoolean ps5_eglSwapBuffers(EGLDisplay, EGLSurface);
#define HOST(n)
#define OWN(n) extern void own_##n(void) __asm__("ps5_" #n);
#include "egl.def"
#undef OWN
void* core_import(const char* name) { /* the list the console uses */
#define OWN(n) if (!strcmp(name, #n)) return (void*)own_##n;
#include "egl.def"
#undef OWN
  return NULL;
}
/* A PC thread never counts as entered, so every callback comes by here. (tests/sdl/fake_console.c has its own.) */
__attribute__((weak)) int guest_thread_enter_slow(int system_thread) { pc_entered += system_thread; return 0; }
