// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdio.h>
#include "loader.h"
int main(void) {
  uint8_t p[4096];
  /* Text and read-only data in one page: read+execute. */
  pp_range a[] = {{0, 0x1100, PP_R}, {0x2000, 0x5000, PP_R | PP_X}, {0x9000, 0x9100, PP_R}, {0xa000, 0xd000, PP_R | PP_W}};
  assert(pp_compute(a, 4, NULL, 0x4000, p, 5) == 0);
  assert(p[0] == (PP_R | PP_X) && p[1] == (PP_R | PP_X) && p[2] == (PP_R | PP_W) && p[3] == (PP_R | PP_W) && p[4] == 0);
  /* The same with 4 KB pages: nothing shared. */
  assert(pp_compute(a, 4, NULL, 0x1000, p, 16) == 0);
  assert(p[0] == PP_R && p[1] == PP_R && p[2] == (PP_R | PP_X) && p[5] == 0 && p[9] == PP_R && p[10] == (PP_R | PP_W));
  /* Code and writable data in one 16 KB page: conflict reported. */
  pp_range b[] = {{0, 0x1000, PP_R | PP_X}, {0x3000, 0x5000, PP_R | PP_W}};
  assert(pp_compute(b, 2, NULL, 0x4000, p, 2) == 1);
  assert(pp_compute(b, 2, NULL, 0x1000, p, 5) == 0);
  /* RELRO removes W only from pages without other writable bytes. */
  pp_range c[] = {{0x100, 0xa000, PP_R | PP_W}}, relro = {0x100, 0x6000, 0};
  assert(pp_compute(c, 1, &relro, 0x4000, p, 3) == 0);
  assert(p[0] == PP_R && p[1] == (PP_R | PP_W) && p[2] == (PP_R | PP_W));
  /* The real layouts (rs2client, libcrypto 1.1, libssl 1.1): no conflicts. */
  pp_range cl[] = {{0, 0x9ac38, PP_R}, {0x9b000, 0x1772441, PP_R | PP_X}, {0x1773000, 0x1e204d5, PP_R}, {0x1e21560, 0x212e200, PP_R | PP_W}, {0x212f000, 0x21313a0, PP_R | PP_W}};
  pp_range cr = {0x1e21560, 0x1e63000, 0};
  assert(pp_compute(cl, 5, &cr, 0x4000, p, 0x2134000 / 0x4000) == 0);
  assert(p[0x98000 / 0x4000] == (PP_R | PP_X) && p[0x1770000 / 0x4000] == (PP_R | PP_X));
  assert(p[0x1e20000 / 0x4000] == PP_R && p[0x1e60000 / 0x4000] == (PP_R | PP_W));
  pp_range cy[] = {{0, 0x77978, PP_R}, {0x78000, 0x213c3d, PP_R | PP_X}, {0x214000, 0x2a4778, PP_R}, {0x2a5a90, 0x2d6fa0, PP_R | PP_W}, {0x2d7000, 0x2f5ff0, PP_R | PP_W}};
  assert(pp_compute(cy, 5, NULL, 0x4000, p, 0x2f8000 / 0x4000) == 0);
  pp_range ss[] = {{0, 0x1bd20, PP_R}, {0x1c000, 0x6acd9, PP_R | PP_X}, {0x6b000, 0x8477c, PP_R}, {0x865f0, 0x92930, PP_R | PP_W}, {0x93000, 0x98c48, PP_R | PP_W}};
  assert(pp_compute(ss, 5, NULL, 0x4000, p, 0x9c000 / 0x4000) == 0);
  return 0;
}
