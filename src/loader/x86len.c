// SPDX-License-Identifier: GPL-3.0-or-later
/* A small x86-64 instruction length decoder. It only knows enough to walk from
 * one instruction to the next and to see the memory operand. */
#include <string.h>
#include "x86len.h"

enum { N = 0, M = 1, I8 = 2, IZ = 4, BAD = 8, I16 = 16, I32 = 32 }; /* ModRM, immediates */

static int one_byte(uint8_t op) {
  if (op < 0x40) {
    static const uint8_t low[8] = {M, M, M, M, I8, IZ, BAD, BAD};
    return low[op & 7];
  }
  switch (op) {
    case 0x63: return M;
    case 0x68: return IZ;
    case 0x69: return M | IZ;
    case 0x6a: return I8;
    case 0x6b: case 0x80: case 0x83: case 0xc0: case 0xc1: case 0xc6: return M | I8;
    case 0x81: case 0xc7: return M | IZ;
    case 0xa8: case 0xcd: case 0xeb: return I8;
    case 0xa9: return IZ;
    case 0xc2: case 0xca: return I16;
    case 0xc8: return I16 | I8;
    case 0xe8: case 0xe9: return I32;
    case 0x60: case 0x61: case 0x62: case 0x82: case 0x9a: case 0xc4: case 0xc5: case 0xce:
    case 0xd4: case 0xd5: case 0xd6: case 0xea: return BAD;
  }
  if (op >= 0x70 && op <= 0x7f) return I8;
  if (op >= 0x84 && op <= 0x8f) return M;
  if (op >= 0xb0 && op <= 0xb7) return I8;
  if (op >= 0xb8 && op <= 0xbf) return IZ; /* 8 bytes with REX.W, see below */
  if (op >= 0xd0 && op <= 0xd3) return M;
  if (op >= 0xd8 && op <= 0xdf) return M;
  if (op >= 0xe0 && op <= 0xe7) return I8;
  if (op == 0xf6 || op == 0xf7 || op == 0xfe || op == 0xff) return M; /* test imm, see below */
  return N;
}

static int two_byte(uint8_t op) {
  if (op >= 0x80 && op <= 0x8f) return I32;
  if ((op >= 0x30 && op <= 0x37) || (op >= 0xc8 && op <= 0xcf)) return N;
  switch (op) {
    case 0x05: case 0x06: case 0x07: case 0x08: case 0x09: case 0x0b: case 0x0e: case 0x77:
    case 0xa0: case 0xa1: case 0xa2: case 0xa8: case 0xa9: case 0xaa: return N;
    case 0x04: case 0x0a: case 0x0c: case 0x24: case 0x25: case 0x26: case 0x27:
    case 0x39: case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x7a: case 0x7b: return BAD;
    case 0x0f: case 0x70: case 0x71: case 0x72: case 0x73: case 0xa4: case 0xac: case 0xba:
    case 0xc2: case 0xc4: case 0xc5: case 0xc6: return M | I8;
  }
  return M;
}

int x86_decode(const uint8_t* p, size_t max, x86_insn* o) {
  uint8_t b[24] = {0}; /* padded copy: no bounds checks below */
  size_t i = 0;
  int kind, a32 = 0;
  memcpy(b, p, max < 15 ? max : 15);
  memset(o, 0, sizeof *o);
  for (;; ++i) {
    uint8_t c = b[i];
    if (c == 0x64) o->fs = 1;
    else if (c == 0x65) o->fs = 0;
    else if (c == 0x66) o->op16 = 1;
    else if (c == 0x67) a32 = 1;
    else if (c != 0xf2 && c != 0xf3 && c != 0xf0 && c != 0x2e && c != 0x36 && c != 0x3e && c != 0x26) break;
    if (i > 13) return 0;
  }
  int rexx = 0; /* REX.X: SIB index 100 is then r12, not "none" */
  if ((b[i] & 0xf0) == 0x40) { o->rexw = b[i] >> 3 & 1; rexx = b[i++] >> 1 & 1; }
  uint8_t c = b[i++];
  if (c == 0xc5) { o->vex = 1; o->map = 1; ++i; }
  else if (c == 0xc4) { o->vex = 1; rexx = !(b[i] & 0x40); o->map = b[i] & 31; o->rexw = b[i + 1] >> 7; i += 2; }
  else if (c == 0x62) { o->vex = 1; rexx = !(b[i] & 0x40); o->map = b[i] & 7; o->rexw = b[i + 1] >> 7; i += 3; }
  else if (c == 0x8f && (b[i] & 31) >= 8) { o->vex = 1; o->map = b[i] & 31; o->rexw = b[i + 1] >> 7; i += 2; }
  else if (c == 0x0f) {
    c = b[i++];
    o->map = 1;
    if (c == 0x38) { o->map = 2; c = b[i++]; }
    else if (c == 0x3a) { o->map = 3; c = b[i++]; }
  }
  if (o->vex) {
    c = b[i++];
    switch (o->map) {
      case 1: kind = c == 0x77 ? N : M;
              if ((c >= 0x70 && c <= 0x73) || c == 0xc2 || (c >= 0xc4 && c <= 0xc6)) kind = M | I8;
              break;
      case 2: case 5: case 6: case 9: kind = M; break;
      case 3: case 8: kind = M | I8; break;
      case 10: kind = M | I32; break;
      default: return 0;
    }
  } else kind = o->map == 0 ? one_byte(c) : o->map == 1 ? two_byte(c) : o->map == 2 ? M : M | I8;
  if (kind & BAD) return 0;
  o->op = c;
  if (kind & M) {
    uint8_t m = b[i++];
    int mod = m >> 6, rm = m & 7, disp = mod == 1 ? 1 : mod == 2 ? 4 : 0;
    /* mov to/from control registers ignores mod */
    if (o->map == 1 && !o->vex && c >= 0x20 && c <= 0x23) mod = 3, disp = 0;
    o->has_modrm = 1;
    o->modrm = m;
    if (mod != 3) {
      if (rm == 4) {
        uint8_t sib = b[i++];
        if ((sib & 7) == 5 && mod == 0) { disp = 4; o->absolute = (sib >> 3 & 7) == 4 && !rexx; }
      } else if (rm == 5 && mod == 0) { disp = 4; o->riprel = 1; }
      if (disp == 4) { o->disp_off = (uint8_t)i; memcpy(&o->disp, b + i, 4); }
      i += (size_t)disp;
    }
    if (o->map == 0 && !o->vex && (m >> 3 & 7) < 2) {
      if (c == 0xf6) kind |= I8;
      if (c == 0xf7) kind |= IZ;
    }
  }
  if (o->map == 0 && !o->vex) {
    if (c >= 0xa0 && c <= 0xa3) { o->moffs = 1; i += a32 ? 4 : 8; }
    if (c >= 0xb8 && c <= 0xbf && o->rexw) { i += 8; kind = N; }
  }
  if (kind & I8) ++i;
  if (kind & I16) i += 2;
  if (kind & I32) i += 4;
  if (kind & IZ) i += o->op16 && !o->rexw ? 2 : 4;
  if (i > 15 || i > max) return 0;
  return o->len = (uint8_t)i;
}
