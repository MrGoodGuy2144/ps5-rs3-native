// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef struct {
  uint8_t len;
  uint8_t fs;        /* has an %fs prefix */
  uint8_t rexw, op16;
  uint8_t map;       /* 0 one-byte, 1 = 0F, 2 = 0F38, 3 = 0F3A, others VEX/EVEX/XOP */
  uint8_t vex;       /* VEX, EVEX or XOP encoded */
  uint8_t op;
  uint8_t has_modrm, modrm;
  uint8_t absolute;  /* memory operand is a bare disp32: no base, no index, not rip */
  uint8_t moffs;     /* mov al/ax/eax/rax with a 64-bit address */
  uint8_t riprel;
  uint8_t disp_off;  /* where the disp32 starts, valid when absolute */
  int32_t disp;
} x86_insn;
/* Length and memory operand of one 64-bit mode instruction; 0 = not valid. */
int x86_decode(const uint8_t* p, size_t max, x86_insn* out);
