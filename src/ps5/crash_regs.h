// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 ZackBeal (taken from slx, crash_ctx.h; only the PS5 part)
#pragma once
#include <stdint.h>

/* Decoded crash registers, filled from a signal handler ucontext pointer.
 * All functions here are async-signal-safe: plain byte loads and stores only,
 * no library calls and no alignment assumptions. */
typedef struct {
  uint64_t rip, rsp, rax, rbx, rcx, rdx, rdi, rsi;
  uint64_t r8, r9, r10, r11, rbp, mc_addr;
  uint32_t trapno;
  uint64_t err;
  int valid;
} slx_crash_regs;

/* Little-endian u32 from possibly unaligned memory, byte by byte through a
 * volatile unsigned char pointer. Returns 0 for a NULL pointer. */
static inline uint32_t slx_read_u32_le(const void* src) {
  if (!src) return 0;
  const volatile unsigned char* p = (const volatile unsigned char*)src;
  uint32_t v = 0;
  for (int i = 0; i < 4; ++i) v |= (uint32_t)p[i] << (i * 8);
  return v;
}

/* Little-endian u64 from possibly unaligned memory, byte by byte through a
 * volatile unsigned char pointer. Returns 0 for a NULL pointer. */
static inline uint64_t slx_read_u64_le(const void* src) {
  if (!src) return 0;
  const volatile unsigned char* p = (const volatile unsigned char*)src;
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v |= (uint64_t)p[i] << (i * 8);
  return v;
}

static inline void slx_crash_regs_zero(slx_crash_regs* out) {
  volatile unsigned char* p = (volatile unsigned char*)out;
  for (unsigned i = 0; i < sizeof *out; ++i) p[i] = 0;
}

/* PS5 kernel uc_mcontext layout, verified live on the console with a signal
 * context test. The kernel context starts at byte offset 64 of the PS5
 * ucontext_t (uc_mcontext at 0x40), which is 48 bytes past the offset the SDK
 * headers declare (16). Field offsets below are absolute from the start of
 * the ucontext_t passed to the crash handler (mc_trapno at 192, +128 from
 * uc_mcontext, and mc_err at 216, +152). This decoder is always
 * compiled in, on every host, so host tests can exercise it directly.
 * Returns 1 and sets valid=1 on success. Caller must pass a full kernel
 * SA_SIGINFO ucontext_t (at least 256 readable bytes). On NULL ucv or out,
 * zeroes *out (when out is non-NULL) and returns 0. */
static inline int slx_decode_ps5_ucontext(const void* ucv, slx_crash_regs* out) {
  if (!out) return 0;
  slx_crash_regs_zero(out);
  if (!ucv) return 0;
  const unsigned char* b = (const unsigned char*)ucv;
  out->rdi = slx_read_u64_le(b + 72);
  out->rsi = slx_read_u64_le(b + 80);
  out->rdx = slx_read_u64_le(b + 88);
  out->rcx = slx_read_u64_le(b + 96);
  out->r8 = slx_read_u64_le(b + 104);
  out->r9 = slx_read_u64_le(b + 112);
  out->rax = slx_read_u64_le(b + 120);
  out->rbx = slx_read_u64_le(b + 128);
  out->rbp = slx_read_u64_le(b + 136);
  out->r10 = slx_read_u64_le(b + 144);
  out->r11 = slx_read_u64_le(b + 152);
  out->trapno = slx_read_u32_le(b + 192);
  out->mc_addr = slx_read_u64_le(b + 200);
  out->err = slx_read_u64_le(b + 216);
  out->rip = slx_read_u64_le(b + 224);
  out->rsp = slx_read_u64_le(b + 248);
  out->valid = 1;
  return 1;
}
