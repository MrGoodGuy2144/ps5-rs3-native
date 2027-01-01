// SPDX-License-Identifier: GPL-3.0-or-later
/* RS3N_BROWSER=1: can the system's browser window show Jagex's sign-in, and does it hand back where the page goes? The log
 * gets the names of what comes back, never the values. Two of the three questions are "only if already signed in". */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "browser.h"
#include "core.h"
#include "core_internal.h"
#include "egl_local.h"

static EGLDisplay g_d;
static EGLSurface g_s;
static int g_picture;
static void picture(void) { /* something behind the window */
  static const EGLint want[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT, EGL_NONE}, core[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3, EGL_NONE};
  EGLConfig c;
  EGLint n = 0;
  g_d = eglGetDisplay(EGL_DEFAULT_DISPLAY);
  egl_host_mode(g_d, 1920, 1080, 60);
  if (!eglInitialize(g_d, NULL, NULL) || !eglBindAPI(EGL_OPENGL_API) || !eglChooseConfig(g_d, want, &c, 1, &n) || n < 1) goto bad;
  g_s = egl_host_screen(g_d, c, 1920, 1080);
  EGLContext x = eglCreateContext(g_d, c, EGL_NO_CONTEXT, core);
  if (g_s == EGL_NO_SURFACE || x == EGL_NO_CONTEXT || !eglMakeCurrent(g_d, g_s, g_s, x)) goto bad;
  g_picture = 1;
  return;
bad:
  core_log_sync("browser test: no picture, error %#x", (unsigned)eglGetError());
}
static void draw(void) {
  if (!g_picture) { usleep(16000); return; }
  glClearColor(0.08f, 0.10f, 0.14f, 1);
  glClear(GL_COLOR_BUFFER_BIT);
  eglSwapBuffers(g_d, g_s);
}
static void describe(int step, const char* what, int e, char* got) {
  char names[300] = "";
  size_t n = 0, all = strlen(got);
  char* mark = strpbrk(got, "?#");
  int kind = mark ? *mark : '-';
  if (mark) {
    *mark = 0;
    for (char *save = NULL, *p = strtok_r(mark + 1, "&#", &save); p && n < sizeof names - 60; p = strtok_r(NULL, "&#", &save)) {
      char* eq = strchr(p, '=');
      if (eq) *eq = 0;
      n += (size_t)snprintf(names + n, sizeof names - n, " %.30s(%zu)", p, eq ? strlen(eq + 1) : 0);
    }
  }
  core_log_sync("browser test %d, %s: %s (%#x), %zu characters, after %c:%s", step, what, e > 0 ? "the address came back" : e ? "error" : "closed without an address", (unsigned)e, all, kind, names);
}
#define ACCOUNT "https://account.jagex.com/oauth2/auth?"
#define REDIRECT "https://secure.runescape.com/m=weblogin/launcher-redirect"
#define LAUNCHER ACCOUNT "client_id=com_jagex_auth_desktop_launcher&redirect_uri=https%3A%2F%2Fsecure.runescape.com%2Fm%3Dweblogin%2Flauncher-redirect" \
  "&response_type=code&scope=openid%20offline%20gamesso.token.create%20user.profile.read&state=rs3nbrowsertest&code_challenge_method=S256&code_challenge="
void browser_test(void) {
  static char got[16384], url[1500];
  char random[44];
  unsigned char bytes[43];
  core_random(bytes, sizeof bytes);
  for (int i = 0; i < 43; ++i) random[i] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"[bytes[i] & 63];
  random[43] = 0; /* nobody knows what it is the hash of: a code made in this test cannot be used */
  picture();
  for (int i = 0; i < 30; ++i) draw();
  snprintf(url, sizeof url, "%s%s&prompt=none", LAUNCHER, random);
  core_notify("Browser test 1 of 3: if you are asked, confirm that you are human. Do not sign in.");
  int e = browser_ask(url, REDIRECT, got, sizeof got, draw);
  describe(1, "launcher, without signing in", e, got);
  for (int i = 0; i < 60; ++i) draw();
  core_notify("Browser test 2 of 3: the same again");
  snprintf(url, sizeof url, ACCOUNT "client_id=1fddee4e-b100-4f4e-b2b0-097f9088f9d2&redirect_uri=http%%3A%%2F%%2Flocalhost&response_type=id_token%%20code&scope=openid%%20offline&state=rs3nbrowsertest&nonce=%s&prompt=none", random);
  e = browser_ask(url, "http://localhost", got, sizeof got, draw);
  describe(2, "game, without signing in", e, got);
  for (int i = 0; i < 60; ++i) draw();
  core_notify("Browser test 3 of 3: look at the sign-in page, then close it. Do not sign in yet.");
  snprintf(url, sizeof url, "%s%s&prompt=login", LAUNCHER, random);
  e = browser_ask(url, REDIRECT, got, sizeof got, draw);
  describe(3, "sign-in page", e, got);
  memset(got, 0, sizeof got);
  core_notify("Browser test finished");
  for (int i = 0; i < 240; ++i) draw();
}
