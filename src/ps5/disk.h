// SPDX-License-Identifier: GPL-3.0-or-later
/* Writing to the console's drive. The client never asks for its caches to be written out. What it wrote then piles up
 * in the system until every write of the app stands still for many seconds, so a thread writes it out all the time. */
#pragma once
#include <stddef.h>
#include <stdint.h>

void disk_start(void);                  /* once, before the program runs */
void disk_opened(int fd);               /* a file, not a socket */
void disk_closed(int fd);
int64_t disk_write(int fd, const void* p, size_t n); /* as write(): -1 and the console's errno */
int64_t disk_read(int fd, void* p, size_t n);
int disk_sync(int fd);
/* Text that may be written later: to `name` in our folder, a fresh file after 2 MB. Never waits for the drive. */
enum { DISK_DRIVER_LOG, DISK_LOGS };
void disk_log(int which, const char* text, size_t n);
void disk_log_flush(void);              /* writes it now */
void disk_report(void);                 /* numbers since the last report, and a call that hangs */
