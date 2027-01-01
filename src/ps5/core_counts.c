// SPDX-License-Identifier: GPL-3.0-or-later
/* A driver built with PGO=gen counts how often its code runs; this writes the counters to driver-counts.bin once a
 * minute. tools/console/profraw.py makes a profile for the compiler of them. Without counters there is nothing to do. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include "core_internal.h"

extern const char first[] __asm__("__start___llvm_prf_cnts") __attribute__((weak, visibility("hidden")));
extern const char last[] __asm__("__stop___llvm_prf_cnts") __attribute__((weak, visibility("hidden")));
int __llvm_profile_runtime; /* the compiler's code asks for it */

static void* writer(void* unused) {
  static const char file[] = GUEST_DIR "/driver-counts.bin", next[] = GUEST_DIR "/driver-counts.new";
  const size_t size = (size_t)(last - first);
  (void)unused;
  for (;;) {
    sleep(60);
    int fd = open(next, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    int bad = fd < 0 || write(fd, first, size) != (ssize_t)size;
    if (fd >= 0 && close(fd)) bad = 1;
    if (bad || rename(next, file)) core_log("counters: cannot be written (error %d)", errno);
    else core_log("counters: %zu KB written", size >> 10);
  }
  return NULL;
}
void core_counts_start(void) {
  pthread_t t;
  if (!first || first == last) return;
  core_log_sync("counters: this driver counts its own work and is slower for it");
  if (!pthread_create(&t, NULL, writer, NULL)) pthread_detach(t);
}
