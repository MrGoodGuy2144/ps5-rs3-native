// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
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
#include "disk.h"
#include "loader.h"
#include "sce.h"

int core_log_file = -1;
static struct timespec g_start;

void core_log_open(int go_on) {
  clock_gettime(CLOCK_MONOTONIC, &g_start);
  mkdir(GUEST_DIR, 0777);
  if (!go_on) rename(GUEST_DIR "/log.txt", GUEST_DIR "/log-before.txt"); /* the run before stays readable */
  core_log_file = open(GUEST_DIR "/log.txt", O_WRONLY | O_CREAT | (go_on ? 0 : O_TRUNC) | O_APPEND, 0666);
}

/* With sync, one write() per line and no waiting for a lock: safe from the crash handler. */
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
  sceKernelDebugOutText(0, b); /* first: the drive may stand still */
  if (!sync && disk_log_later()) { disk_log(DISK_APP_LOG, b, (size_t)n); return; }
  disk_log_try(DISK_APP_LOG); /* the lines before this one */
  if (core_log_file >= 0 && write(core_log_file, b, (size_t)n) == n && sync) fsync(core_log_file);
}
void core_log(const char* fmt, ...) { va_list ap; va_start(ap, fmt); line(0, fmt, ap); va_end(ap); }
void core_log_sync(const char* fmt, ...) { va_list ap; va_start(ap, fmt); line(1, fmt, ap); va_end(ap); }
/* Every import call of a test, in tests/<name>.calls: what it did last stays readable
 * however the app ends. Only the first CALLS_MAX calls. */
#define CALLS_MAX 20000
static int g_calls = -1, g_calls_left;
int g_note_calls;
void core_calls_open(const char* path) {
  int old = g_calls;
  g_note_calls = 0;
  g_calls = path ? open(path, O_WRONLY | O_CREAT | O_TRUNC | O_APPEND, 0666) : -1;
  if (old >= 0) close(old);
  g_calls_left = CALLS_MAX;
  g_note_calls = g_calls >= 0;
}
void core_calls_note(const char* name, const char* image, unsigned long off) {
  char b[200];
  int e = errno;
  if (__atomic_sub_fetch(&g_calls_left, 1, __ATOMIC_RELAXED) < 0) { g_note_calls = 0; return; }
  int n = snprintf(b, sizeof b, "%d %.100s %.40s+%#lx\n", guest_thread_entered() ? guest_self()->number : 0, name, image, off);
  if (write(g_calls, b, (size_t)n) < 0) g_note_calls = 0;
  errno = e;
}
void core_flush(void) { disk_log_try(DISK_APP_LOG); if (core_log_file >= 0) fsync(core_log_file); }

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
