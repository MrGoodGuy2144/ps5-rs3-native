// SPDX-License-Identifier: GPL-3.0-or-later
/* Shared by the EGL files. egl.c and egl_show.c know nothing of the console and also run on the PC on Mesa;
 * egl_console.c (console) and tests/egl/pc.c have the egl_host_* functions. */
#pragma once
#define GL_GLEXT_PROTOTYPES 1
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>

struct egl_surface {
  EGLSurface real;            /* the driver's surface: an off-screen one also for windows */
  EGLConfig config;
  int width, height;
  int window;                 /* SDL window id, 0: a pbuffer of the program */
  int interval;
  int current;                /* threads that use it */
  int destroyed;
  int on_screen;              /* RS3N_DIRECT=1: `real` is the screen itself */
  struct egl_surface* next;
};

/* ---- egl_show.c: puts a finished picture on the screen ---- */
/* Before the first eglInitialize: chooses the screen mode. */
void egl_show_mode(EGLDisplay d);
/* The screen itself for the program, if its size fits and the direct way was asked for; else EGL_NO_SURFACE. */
EGLSurface egl_show_direct(EGLDisplay d, EGLConfig c, int width, int height);
/* Shows `s`, whose context is current. Leaves a context of our own current: the caller puts the program's back.
 * *switched tells whether that is needed. Returns 1, or 0 after an error. */
int egl_show(EGLDisplay d, const struct egl_surface* s, int* switched);
/* The same on the driver's second thread, after everything the program has drawn: returns at once, except that it waits for
 * the picture before. 1: on its way. 0: not possible now (or that picture failed), use egl_show(). */
int egl_show_later(EGLDisplay d, const struct egl_surface* s);
void egl_show_wait(void); /* until no picture is on its way; before surfaces or contexts change */

/* ---- the platform ---- */
extern const EGLint egl_host_attributes[];                      /* added to every eglChooseConfig, ends with EGL_NONE */
void egl_host_mode(EGLDisplay d, int width, int height, int hz); /* before the first eglInitialize */
EGLSurface egl_host_screen(EGLDisplay d, EGLConfig c, int width, int height);
int egl_host_hz(EGLDisplay d);                                  /* what the screen really does, 0: unknown */
int egl_host_has_gl(const char* name);                          /* 0: the driver knows the name but has no such function */
void egl_host_memory(void);
void egl_host_times(int frames); /* logs where the driver spent its time in them; 0: only starts */
void egl_host_settings(void); /* before the driver starts */
void egl_host_gl_thread(void); /* with the program's context current, once per frame */
/* For egl_show_later(). run() is called on the second thread; there, borrow() makes our context current, show() shows what was
 * drawn and give_back() makes the program's context current again. All return 0 if they cannot. */
int egl_host_later(void (*run)(void*), void* data);
int egl_host_borrow(EGLSurface draw, EGLSurface read, EGLContext x);
int egl_host_show(int interval);
int egl_host_give_back(void);
EGLContext egl_host_plain_context(EGLDisplay d, EGLConfig c, const EGLint* attributes); /* without a second thread */
void egl_host_try(void);       /* every 10 s: the next setting of RS3N_TRY */
void egl_host_save_shader(unsigned program, unsigned type, const char* text, size_t size);                                     /* one log line */

void egl_thread_ends(void); /* lets go of the thread's context; called for every ending thread of the program */
