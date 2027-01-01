// SPDX-License-Identifier: GPL-3.0-or-later
/* A write cache for the program's files. After some ten thousand write() calls the PS5 slows an app down to about 30
 * of them per second, whatever their size, and the client's caches write 4 KB at a time. So writes only reach memory,
 * and a thread of ours writes them out later, as blocks of 64 KB and more. Numbers of errors are the console's. */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

int cache_opened(int fd, const char* path, int flags, int truncate); /* -1: errno */
void cache_closed(int fd);              /* before close(); what is not written yet is kept */
void cache_dup2(int fd, int to);        /* after dup2(), when fd is closed next */
int cache_has(int fd);                  /* 0: the calls below must not be used */
int64_t cache_read(int fd, void* p, size_t n);
int64_t cache_write(int fd, const void* p, size_t n);
int64_t cache_seek(int fd, int64_t off, int whence);
int cache_truncate(int fd, int64_t n);
int cache_sync(int fd);
int cache_forget(int fd);               /* writes it out; then the descriptor is an ordinary one again */
int64_t cache_size(uint64_t dev, uint64_t ino, int64_t host_size); /* the size the program must see */
/* Writes out what is older than `age` (nanoseconds). Returns the bytes that are still waiting. */
size_t cache_step(int64_t now, int64_t age);
