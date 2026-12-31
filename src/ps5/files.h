// SPDX-License-Identifier: GPL-3.0-or-later
/* What the files area offers to the other areas. */
#pragma once
#include <stddef.h>
#include <stdint.h>

/* Where the program's files are; default /data/rs3-native. Set before the program starts. */
void files_set_root(const char* dir);
void files_set_cwd(const char* dir);          /* default <root>/home */
extern const char* g_guest_path;              /* core: the program's own path, for /proc/self/exe */
/* Console path for a path of the program (see files_path.c). NULL and Linux errno on failure. */
const char* files_host_path(const char* guest, char out[1024]);
/* At exit: writes out all buffered FILE data. Never blocks for long. */
void files_flush_all(void);
/* Before another program starts in this process: stdin, stdout and stderr as new. */
void files_reset(void);
/* Optional: frees the thread's scratch block (guest_thread.files_private). */
void files_thread_end(void);
/* net area: ioctl on a socket; Linux request numbers, sets the program's errno. */
int ps5_net_ioctl(int fd, uint64_t request, void* arg);
