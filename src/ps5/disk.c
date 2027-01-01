// SPDX-License-Identifier: GPL-3.0-or-later
#include "disk.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "core.h"
#include "core_internal.h"
#include "files_cache.h"

enum { MOST = 4096, PAUSE_US = 200000, ROOM = 256 << 10, SLOW_MS = 250 };
#define AGE_NS 8000000000
static size_t g_waiting = 1; /* bytes; not known yet */
static int g_running, g_finish;
enum { WRITE, READ, SYNC, KINDS };
static const char* const kind_name[KINDS] = {"write", "read", "flush"};
static uint8_t g_file[MOST];
static struct { uint64_t calls, bytes, ns, longest; } g_sum[KINDS];
static struct { int64_t since; int fd; } g_now[KINDS]; /* one of the calls running now */

static int64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec; }
static int is_file(int fd) { return (unsigned)fd < MOST && __atomic_load_n(&g_file[fd], __ATOMIC_ACQUIRE); }
static int64_t begin(int kind, int fd) {
  int64_t t = now_ns();
  __atomic_store_n(&g_now[kind].fd, fd, __ATOMIC_RELAXED);
  __atomic_store_n(&g_now[kind].since, t, __ATOMIC_RELEASE);
  return t;
}
static void end(int kind, int fd, int64_t from, int64_t bytes) {
  int saved = errno;
  uint64_t ns = (uint64_t)(now_ns() - from);
  __atomic_store_n(&g_now[kind].since, 0, __ATOMIC_RELEASE);
  __atomic_add_fetch(&g_sum[kind].calls, 1, __ATOMIC_RELAXED);
  if (bytes > 0) __atomic_add_fetch(&g_sum[kind].bytes, (uint64_t)bytes, __ATOMIC_RELAXED);
  __atomic_add_fetch(&g_sum[kind].ns, ns, __ATOMIC_RELAXED);
  if (ns > __atomic_load_n(&g_sum[kind].longest, __ATOMIC_RELAXED)) __atomic_store_n(&g_sum[kind].longest, ns, __ATOMIC_RELAXED);
  if (ns > SLOW_MS * 1000000ull) core_log("drive: a %s of %lld bytes, file %d, took %llu ms", kind_name[kind], (long long)bytes, fd, (unsigned long long)ns / 1000000);
  errno = saved;
}

void disk_opened(int fd) { if ((unsigned)fd < MOST) { __atomic_store_n(&g_file[fd], 1, __ATOMIC_RELEASE); } }
void disk_closed(int fd) { if ((unsigned)fd < MOST) { __atomic_store_n(&g_file[fd], 0, __ATOMIC_RELEASE); } }
int64_t disk_write(int fd, const void* p, size_t n) {
  if (!is_file(fd)) return write(fd, p, n);
  int64_t t = begin(WRITE, fd), r = write(fd, p, n);
  end(WRITE, fd, t, r);
  return r;
}
int64_t disk_read(int fd, void* p, size_t n) {
  if (!is_file(fd)) return read(fd, p, n);
  int64_t t = begin(READ, fd), r = read(fd, p, n);
  end(READ, fd, t, r);
  return r;
}
int disk_sync(int fd) {
  int64_t t = begin(SYNC, fd);
  int r = fsync(fd);
  end(SYNC, fd, t, 0);
  return r;
}

/* ---- logs that are written later ---- */
static struct { const char *name, *before; pthread_mutex_t adding, writing; char text[2][ROOM]; size_t used, lost, size; int half, fd; } g_log[DISK_LOGS] = {
  {.name = GUEST_DIR "/driver.txt", .before = GUEST_DIR "/driver-before.txt", .adding = PTHREAD_MUTEX_INITIALIZER, .writing = PTHREAD_MUTEX_INITIALIZER, .fd = -1},
  {.adding = PTHREAD_MUTEX_INITIALIZER, .writing = PTHREAD_MUTEX_INITIALIZER, .fd = -1},
  {.name = GUEST_DIR "/profile.txt", .before = GUEST_DIR "/profile-before.txt", .adding = PTHREAD_MUTEX_INITIALIZER, .writing = PTHREAD_MUTEX_INITIALIZER, .fd = -1}};
void disk_log(int i, const char* text, size_t n) {
  pthread_mutex_lock(&g_log[i].adding);
  if (g_log[i].used + n > ROOM) g_log[i].lost += n;
  else { memcpy(g_log[i].text[g_log[i].half] + g_log[i].used, text, n); g_log[i].used += n; }
  pthread_mutex_unlock(&g_log[i].adding);
}
static void log_flush(int i, int try) {
  if (!try) { pthread_mutex_lock(&g_log[i].writing); pthread_mutex_lock(&g_log[i].adding); }
  else {
    if (pthread_mutex_trylock(&g_log[i].writing)) return;
    if (pthread_mutex_trylock(&g_log[i].adding)) { pthread_mutex_unlock(&g_log[i].writing); return; }
  }
  const char* text = g_log[i].text[g_log[i].half];
  size_t n = g_log[i].used, lost = g_log[i].lost;
  g_log[i].half ^= 1;
  g_log[i].used = g_log[i].lost = 0;
  pthread_mutex_unlock(&g_log[i].adding);
  if (i == DISK_APP_LOG) { if (n && core_log_file >= 0 && write(core_log_file, text, n) < 0) lost += n; }
  else if (n && (g_log[i].fd < 0 || g_log[i].size > (size_t)2 << 20)) {
    if (g_log[i].fd >= 0) { disk_closed(g_log[i].fd); close(g_log[i].fd); }
    rename(g_log[i].name, g_log[i].before);
    g_log[i].fd = open(g_log[i].name, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    g_log[i].size = 0;
    disk_opened(g_log[i].fd);
  }
  if (i != DISK_APP_LOG && n && g_log[i].fd >= 0 && disk_write(g_log[i].fd, text, n) > 0) g_log[i].size += n;
  pthread_mutex_unlock(&g_log[i].writing);
  if (lost) core_log("drive: %zu bytes of a log left out, it could not be written fast enough", lost);
}
void disk_log_flush(void) { for (int i = 0; i < DISK_LOGS; ++i) log_flush(i, 0); }
void disk_log_try(int i) { log_flush(i, 1); }

/* ---- the thread that writes them ---- */
#ifndef __linux__
int scePthreadSetprio(pthread_t thread, int priority); /* 256 is the highest, 700 normal */
#endif
static int logs_full(void) {
  int full = 0;
  for (int i = 0; i < DISK_LOGS; ++i) {
    pthread_mutex_lock(&g_log[i].adding);
    full |= g_log[i].used > ROOM / 4;
    pthread_mutex_unlock(&g_log[i].adding);
  }
  return full;
}
static int64_t g_hurry; /* since when; 0: no */
void disk_hurry(int on) { __atomic_store_n(&g_hurry, on ? now_ns() : 0, __ATOMIC_RELEASE); }
static void* writer(void* unused) {
  int64_t told = 0;
  (void)unused;
#ifndef __linux__
  scePthreadSetprio(pthread_self(), 500);
#endif
  for (int round = 0;; ++round) {
    for (int i = 0; i < PAUSE_US / 20000 && !__atomic_load_n(&g_hurry, __ATOMIC_ACQUIRE) && !__atomic_load_n(&g_finish, __ATOMIC_ACQUIRE); ++i) usleep(20000);
    int finish = __atomic_load_n(&g_finish, __ATOMIC_ACQUIRE);
    int64_t hurry = __atomic_load_n(&g_hurry, __ATOMIC_ACQUIRE);
    if (hurry || finish) usleep(20000);
    /* The client keeps databases without a journal and touches the same blocks again and again: a block goes out some
     * seconds after its first change, or all of them at once when the PS5's menu opens, before one can end the app. */
    size_t before = __atomic_load_n(&g_waiting, __ATOMIC_RELAXED), left = cache_step(now_ns(), finish || hurry ? INT64_MIN : AGE_NS);
    __atomic_store_n(&g_waiting, left, __ATOMIC_RELEASE);
    if (hurry && hurry != told && !left) {
      told = hurry;
      core_log("drive: the PS5's menu is open; everything written after %lld ms (%zu KB waited)", (long long)(now_ns() - hurry) / 1000000, before >> 10);
    }
    if (finish || hurry || round % 5 == 0 || logs_full()) disk_log_flush(); /* each is a write() call, and those are counted */
    if (finish && !left) __atomic_store_n(&g_finish, 0, __ATOMIC_RELEASE);
  }
  return NULL;
}
void disk_start(void) {
  pthread_t t;
  int e = pthread_create(&t, NULL, writer, NULL);
  if (e) core_log("drive: no thread for writing out (error %d)", e); else { pthread_detach(t); __atomic_store_n(&g_running, 1, __ATOMIC_RELEASE); }
}
int disk_log_later(void) { return __atomic_load_n(&g_running, __ATOMIC_ACQUIRE); }
void disk_finish(int seconds) {
  if (!disk_log_later()) return;
  __atomic_store_n(&g_finish, 1, __ATOMIC_RELEASE);
  for (int i = 0; i < seconds * 50 && __atomic_load_n(&g_finish, __ATOMIC_ACQUIRE); ++i) usleep(20000);
}

void disk_report(void) {
  char b[400];
  int n = 0;
  int64_t now = now_ns();
  for (int k = 0; k < KINDS; ++k) {
    uint64_t calls = __atomic_exchange_n(&g_sum[k].calls, 0, __ATOMIC_RELAXED), bytes = __atomic_exchange_n(&g_sum[k].bytes, 0, __ATOMIC_RELAXED);
    uint64_t ns = __atomic_exchange_n(&g_sum[k].ns, 0, __ATOMIC_RELAXED), longest = __atomic_exchange_n(&g_sum[k].longest, 0, __ATOMIC_RELAXED);
    n += snprintf(b + n, sizeof b - (size_t)n, "%s%llu %ss, %llu KB, %llu ms in all, longest %llu", k ? "; " : "", (unsigned long long)calls, kind_name[k],
                  (unsigned long long)bytes >> 10, (unsigned long long)ns / 1000000, (unsigned long long)longest / 1000000);
    int64_t since = __atomic_load_n(&g_now[k].since, __ATOMIC_ACQUIRE);
    if (since && now - since > 1000000000) core_log("drive: a %s of file %d has been running for %lld ms", kind_name[k], g_now[k].fd, (long long)(now - since) / 1000000);
  }
  core_log("drive: %s; %zu KB waiting", b, __atomic_load_n(&g_waiting, __ATOMIC_ACQUIRE) >> 10);
}
