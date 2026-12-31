// SPDX-License-Identifier: GPL-3.0-or-later
/* Where things lie in a thread's block. No system calls: also tested on the PC. */
#pragma once
#include <string.h>
#include "guest_thread.h"

/* The %fs base must be 64-byte aligned; 0xfca0 is not a multiple of 64. */
#define GUEST_BLOCK_HEAD ((GUEST_TLS_BYTES + 63u) & ~63u)
#define GUEST_BLOCK_BYTES (GUEST_BLOCK_HEAD + sizeof(struct guest_thread))

/* `block` is 64-byte aligned; `host` is the console's 0x40-byte record at B. */
static inline struct guest_thread* guest_block_prepare(void* block, const void* host, int number) {
  memset(block, 0, GUEST_BLOCK_BYTES);
  struct guest_thread* t = (struct guest_thread*)((char*)block + GUEST_BLOCK_HEAD);
  memcpy(t, host, 0x40);
  t->self = (uint64_t)(uintptr_t)t;
  t->magic = GUEST_MAGIC;
  t->host_base = (uint64_t)(uintptr_t)host;
  t->block = block;
  t->number = number;
  return t;
}
