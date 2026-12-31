// SPDX-License-Identifier: GPL-3.0-or-later
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "core.h"
#include "core_internal.h"
#include "loader.h"
#include "sce.h"

static int g_file = -1;
static struct timespec g_start;

void core_log_open(void) {
  clock_gettime(CLOCK_MONOTONIC, &g_start);
  mkdir(GUEST_DIR, 0777);
  rename(GUEST_DIR "/log.txt", GUEST_DIR "/log-before.txt"); /* the run before stays readable */
  g_file = open(GUEST_DIR "/log.txt", O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0666);
}

/* One write() per line: safe from any thread and from the crash handler. */
static void line(int sync, const char* fmt, va_list ap) {
  char b[1200];
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  long ms = (t.tv_sec - g_start.tv_sec) * 1000 + (t.tv_nsec - g_start.tv_nsec) / 1000000;
  int n = snprintf(b, sizeof b, "%6ld.%03ld %3d ", ms / 1000, ms % 1000, guest_thread_entered() ? guest_self()->number : 0);
  n += vsnprintf(b + n, sizeof b - (size_t)n - 2, fmt, ap);
  if (n > (int)sizeof b - 3) n = (int)sizeof b - 3;
  b[n++] = '\n';
  b[n] = 0;
  if (g_file >= 0 && write(g_file, b, (size_t)n) == n && sync) fsync(g_file);
  sceKernelDebugOutText(0, b);
}
void core_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); line(0, fmt, ap); va_end(ap); }
void core_log_sync(const char* fmt, ...) { va_list ap; va_start(ap, fmt); line(1, fmt, ap); va_end(ap); }
void core_flush(void) { if (g_file >= 0) fsync(g_file); }

void core_notify(const char* text) {
  static struct { uint8_t reserved[45]; char message[3075]; } request;
  snprintf(request.message, sizeof request.message, "%s", text);
  sceKernelSendNotificationRequest(0, &request, sizeof request, 0);
}

void core_die(const char* fmt, ...) {
  char b[600];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  core_log_sync("STOPPED: %s", b);
  core_program_ended(ENDED_STOPPED, 126);
}

/* The names the shared loader code uses. */
void ldr_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); line(0, fmt, ap); va_end(ap); }
void ldr_die(const char* fmt, ...) {
  char b[600];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  core_die("%s", b);
}
