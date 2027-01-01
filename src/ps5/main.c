// SPDX-License-Identifier: GPL-3.0-or-later
/* App start: settings from /data/rs3-native, then either the test programs listed
 * in run-tests.txt or the client. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "core_internal.h"
#include "browser.h"
#include "client.h"
#include "signin.h"
#include "start_settings.h"
#include "disk.h"
#include "sce.h"
#include "settings.h"

#define MAX_LINES 512

/* Lines of a text file; empty lines stay when keep_empty (arguments may be empty). NULL if there is no file. */
static char** read_lines(const char* path, int keep_empty, int* count) {
  *count = 0;
  FILE* f = fopen(path, "r");
  if (!f) return NULL;
  char** lines = calloc(MAX_LINES + 1, sizeof *lines);
  static char b[8192];
  while (lines && *count < MAX_LINES && fgets(b, sizeof b, f)) {
    b[strcspn(b, "\r\n")] = 0;
    if (*b || keep_empty) lines[(*count)++] = strdup(b);
  }
  fclose(f);
  return lines;
}

/* Sets NAME=value in the list, replacing an earlier one. */
static void put(char** env, const char* line) {
  const char* eq = strchr(line, '=');
  if (!eq || eq == line) return;
  int i = 0;
  while (env[i] && strncmp(env[i], line, (size_t)(eq - line) + 1)) ++i;
  if (i < MAX_LINES) env[i] = strdup(line);
}

extern int files_output; /* files_fd.c */
char* g_env[MAX_LINES + 1];
static int g_debug;
int core_debug(void) { return g_debug; }

static void close_app(void) {
  disk_finish(5);
  core_flush();
  if (sceSystemServiceLoadExec("exit", NULL) >= 0) sleep(10); /* the system ends the process meanwhile */
  _exit(0);
}

static void put_own(const char* line) { put(g_env, line); }
/* The screen was opened for our own pages; the client wants to open it itself, in a fresh process. */
static void restart_app(void) {
  core_flush();
  int e = sceSystemServiceLoadExec("/app0/eboot.bin", NULL);
  if (e >= 0) sleep(20);
  core_log_sync("the app does not start itself again (%#x)", (unsigned)e);
  core_notify("Ready. Please start RuneScape again.");
  sleep(3);
  close_app();
}

static int same_file(const char* a, const char* b) {
  FILE *x = fopen(a, "rb"), *y = fopen(b, "rb");
  int same = x && y, c;
  while (same && (c = fgetc(x)) != EOF) same = c == fgetc(y);
  if (same) same = fgetc(y) == EOF;
  if (x) fclose(x);
  if (y) fclose(y);
  return same;
}

/* run-tests.txt, one test per line: [+option ...] name [arguments]; '#' starts a comment.
 * The program is tests/name, its output goes to tests/name.out and must equal
 * tests/name.expected if that exists. Options:
 *   +native     no program: the checks of core_selftest.c
 *   +openssl    load the client's libcrypto and libssl as well
 *   +status=N   it must end with N instead of 0
 *   +crash      it must crash        +stop  it must be stopped by us
 *   +limit=N    seconds until it is given up (60)
 *   +client     alone on the last line: then start the client
 *   +calls      notes every import call in tests/name.calls
 * If a test takes the whole app down, the next start goes on after it (running.txt). */
#define RUNNING GUEST_DIR "/running.txt"
static int g_from, g_pass, g_fail;
static int read_running(void) { /* 1: the last run ended in the middle of a test */
  FILE* f = fopen(RUNNING, "r");
  if (!f) return 0;
  int ok = fscanf(f, "%d %d %d", &g_from, &g_pass, &g_fail) == 3;
  fclose(f);
  return ok;
}
static void write_running(int i, int pass, int fail) {
  char b[60];
  int fd = open(RUNNING, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (fd < 0) return;
  int n = snprintf(b, sizeof b, "%d %d %d\n", i, pass, fail);
  if (write(fd, b, (size_t)n) == n) fsync(fd);
  close(fd);
}
static void run_tests(char** lines, int n, int go_on) {
  static const char* const ssl[] = {ASSETS "/lib/libcrypto.so.1.1", ASSETS "/lib/libssl.so.1.1"};
  static const char* const how_text[] = {"ended", "was stopped", "crashed"};
  int pass = g_pass, fail = g_fail, first = 0;
  char text[200];
  if (go_on && g_from >= 0 && g_from < n) {
    core_log_sync("FAIL the app itself ended during: %s", lines[g_from]);
    ++fail;
    first = g_from + 1;
  }
  for (int i = first; i < n; ++i) {
    static char path[300], out[320], want[320];
    char *argv[32], *save = NULL, *line = strdup(lines[i]);
    int argc = 0, status = 0, with_ssl = 0, native = 0, calls = 0, want_how = ENDED_NORMAL, want_status = 0, limit = 60, how, good;
    struct stat st;
    if (!line || line[0] == '#' || !strcmp(line, "+client")) continue;
    write_running(i, pass, fail);
    for (char* w = strtok_r(line, " \t", &save); w && argc < 31; w = strtok_r(NULL, " \t", &save)) {
      if (argc || *w != '+') argv[argc++] = w;
      else if (!strcmp(w, "+native")) native = 1;
      else if (!strcmp(w, "+openssl")) with_ssl = 1;
      else if (!strcmp(w, "+calls")) calls = 1;
      else if (!strcmp(w, "+crash")) want_how = ENDED_CRASHED;
      else if (!strcmp(w, "+stop")) want_how = ENDED_STOPPED;
      else if (!strncmp(w, "+status=", 8)) want_status = atoi(w + 8);
      else if (!strncmp(w, "+limit=", 7)) limit = atoi(w + 7);
      else core_log("run-tests.txt: unknown option %s", w);
    }
    argv[argc] = NULL;
    if (native) {
      core_log_sync("---- TEST native checks");
      good = !core_selftest();
      core_log_sync("%s native checks", good ? "PASS" : "FAIL");
      if (good) ++pass; else ++fail;
      continue;
    }
    if (!argc) continue;
    snprintf(path, sizeof path, GUEST_DIR "/tests/%s", argv[0]);
    snprintf(out, sizeof out, "%s.out", path);
    snprintf(want, sizeof want, "%s.expected", path);
    core_log_sync("---- TEST %s", argv[0]);
    if (stat(path, &st)) { core_log("FAIL %s: no such file", argv[0]); ++fail; continue; }
    int fd = open(out, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    files_output = fd;
    if (calls) { char c[320]; snprintf(c, sizeof c, "%s.calls", path); core_calls_open(c); }
    how = core_program_run(strdup(path), argc, argv, g_env, ssl, with_ssl ? 2 : 0, limit, &status);
    core_calls_open(NULL);
    files_output = -1;
    if (fd >= 0) close(fd);
    int compare = how == ENDED_NORMAL && !stat(want, &st), equal = compare && same_file(out, want);
    good = how == want_how && (how != ENDED_NORMAL || status == want_status) && (!compare || equal);
    core_log_sync("%s %s: %s with %d%s", good ? "PASS" : "FAIL", argv[0], how_text[how], status,
                  !compare ? "" : equal ? ", output as expected" : ", OUTPUT DIFFERS");
    if (good) ++pass; else ++fail;
  }
  snprintf(text, sizeof text, "RS3 Native tests: %d passed, %d failed", pass, fail);
  unlink(RUNNING);
  core_log_sync("DONE %s", text);
  core_notify(text);
}

int main(void) {
  int n, nargs;
  sceSystemServiceHideSplashScreen();
  int go_on = read_running();
  core_log_open(go_on);
  core_log_sync("RS3 Native, build %s %s", __DATE__, __TIME__);
  core_memory_open();
  mkdir(GUEST_DIR "/home", 0777);

  put(g_env, "HOME=" GUEST_DIR "/home");
  put(g_env, "LANG=C.UTF-8");
  put(g_env, "PS5GL_FAST=129983"); /* the graphics driver's fast paths; env.txt can change them */
  put(g_env, "PS5_GLTHREAD=1");
  char** lines = read_lines(GUEST_DIR "/env.txt", 0, &n);
  for (int i = 0; i < n; ++i) put(g_env, lines[i]);
  for (int i = 0; g_env[i]; ++i) if (!strcmp(g_env[i], "RS3N_DEBUG=1")) g_debug = 1;
  core_log("%d settings from env.txt", n); /* never their contents */

  lines = read_lines(GUEST_DIR "/run-tests.txt", 0, &n);
  if (lines) {
    run_tests(lines, n, go_on);
    for (; !n || strcmp(lines[n - 1], "+client");) sleep(1); /* until closed from the PS menu */
    core_log_sync("now the client");
  }

  const char* wish = core_getenv("RS3N_BROWSER");
  if (wish && *wish == '1') { browser_test(); close_app(); }
  switch (signin(core_getenv("JX_SESSION_ID") != NULL, put_own)) {
    case SIGNIN_LEAVE: close_app(); break;
    case SIGNIN_RESTART: restart_app(); break;
    default: break;
  }
  struct client_offer offer;
  if (start_settings_renew(GUEST_DIR "/args.txt", &offer)) core_log_sync("the last start settings are used; old ones can end with \"this session has ended\"");
  switch (client_update(&offer)) {
    case CLIENT_LEAVE: close_app(); break;
    case CLIENT_RESTART: restart_app(); break;
    default: break;
  }
  client_watch();
  settings_restore();
  settings_start();
  core_counts_start();
  core_latency();
  disk_start();
  if (g_debug) core_watch_start();
  char* argv[MAX_LINES + 2] = {GUEST_DIR "/client/rs2client"};
  lines = read_lines(GUEST_DIR "/args.txt", 1, &nargs);
  if (nargs > MAX_LINES) nargs = MAX_LINES;
  for (int i = 0; i < nargs; ++i) argv[i + 1] = lines[i];
  static const char* const libs[] = {ASSETS "/lib/libcrypto.so.1.1", ASSETS "/lib/libssl.so.1.1"};
  int status = 0, how = core_program_run(argv[0], nargs + 1, argv, g_env, libs, 2, 0, &status);
  core_log_sync("the client ended (%d) with status %d", how, status);
  if (how != ENDED_NORMAL) {
    core_notify("RuneScape stopped because of an error. Details: /data/rs3-native/log.txt");
    sleep(8);
  }
  close_app();
}
