// SPDX-License-Identifier: GPL-3.0-or-later
/* The Linux numbers of linux_abi.h against the real headers, and the layout of a thread block.
 * sources: src/ps5/linux_errno.c */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include <sys/uio.h>
#include <time.h>
#include "core_layout.h"
#define SAME(a, b) _Static_assert((a) == (b), #a " / " #b)
#define X(name, linux_nr, console) SAME(name, linux_nr);
LINUX_ERRNO_LIST(X)
#undef X
SAME(sizeof(struct linux_timespec), sizeof(struct timespec));
SAME(sizeof(struct linux_timeval), sizeof(struct timeval));
SAME(sizeof(struct linux_iovec), sizeof(struct iovec));
SAME(sizeof(linux_long), sizeof(long));
static int bad;
#define CHECK(c) do { if (!(c)) { printf("FAIL abi_core line %d: %s\n", __LINE__, #c); bad = 1; } } while (0)
int main(void) {
#define X(name, linux_nr, console) \
  if (console) { CHECK(linux_errno(console) == linux_nr); CHECK(host_errno(linux_nr) == console); } \
  CHECK(!strcmp(linux_strerror(linux_nr), strerror(linux_nr)));
  LINUX_ERRNO_LIST(X)
#undef X
  CHECK(linux_errno(0) == 0 && host_errno(0) == 0 && linux_errno(9999) == EIO);
  uint64_t host[8];
  for (int i = 0; i < 8; ++i) host[i] = 0x1111111111111111ull * (uint64_t)(i + 1);
  host[5] = 0;
  void* block = NULL;
  CHECK(!posix_memalign(&block, 64, GUEST_BLOCK_BYTES));
  memset(block, 0xff, GUEST_BLOCK_BYTES);
  struct guest_thread* t = guest_block_prepare(block, host, 7);
  CHECK(((uintptr_t)t & 63) == 0 && (char*)t - (char*)block >= (long)GUEST_TLS_BYTES);
  CHECK(t->self == (uint64_t)t && t->copied[0] == host[1] && t->copied[1] == host[2] && t->copied[4] == 0);
  CHECK(t->magic == GUEST_MAGIC && t->host_base == (uint64_t)host && t->guest_errno == 0 && t->number == 7);
  for (char* p = (char*)t - GUEST_TLS_BYTES; p < (char*)t; ++p) if (*p) { CHECK(!"thread variables are zero"); break; }
  if (!bad) puts("ok   ps5 abi_core (errno, thread block)");
  return bad;
}
