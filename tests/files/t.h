// SPDX-License-Identifier: GPL-3.0-or-later
/* Shared by tests/files/t_*.c: glibc's function against ps5_<name>. */
#pragma once
#define _GNU_SOURCE
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "files.h"
struct guest_thread* files_test_self(void);
#define GERR (files_test_self()->guest_errno)
static long checks, failures;
#define CHECK(c, ...) do { static int seen; ++checks; if (!(c)) { ++failures; if (++seen <= 5) { printf("     %s:%d %s: ", __FILE__, __LINE__, #c); printf("" __VA_ARGS__); puts(""); } } } while (0)
static inline uint64_t rnd(void) { static uint64_t x = 88172645463325252ull; x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; }
static inline int done(const char* name) {
  printf("%s files %s: %ld checks, %ld different\n", failures ? "FAIL" : "ok  ", name, checks, failures);
  return failures != 0;
}
