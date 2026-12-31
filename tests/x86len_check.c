// SPDX-License-Identifier: GPL-3.0-or-later
/* Compares instruction lengths with objdump. stdin: "hex address, tab, hex bytes"
 * lines (objdump -d --insn-width=16). usage: x86len_check < list */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "x86len.h"
int main(void) {
  static char l[4096]; long n = 0, bad = 0, invalid = 0;
  while (fgets(l, sizeof l, stdin)) {
    char* t = strchr(l, '\t'); if (!t || !strchr(t + 1, '\t')) continue;
    char* insn = strchr(t + 1, '\t'); if (strstr(insn, "(bad)")) { ++invalid; continue; }
    uint8_t b[32]; int k = 0; char* p = t + 1;
    while (p < insn && k < 16) { char* e; long v = strtol(p, &e, 16); if (e == p) break; b[k++] = (uint8_t)v; p = e; while (*p == ' ') ++p; }
    memset(b + k, 0, sizeof b - (size_t)k);
    x86_insn x; int got = x86_decode(b, 16, &x); ++n;
    /* objdump prints fwait (9b) glued to the next x87 instruction */
    if (got != k && !(b[0] == 0x9b && got == 1)) if (bad++ < 12) printf("%d instead of %d: %s", got, k, l);
  }
  printf("%ld instructions, %ld different, %ld skipped as invalid\n", n, bad, invalid); return bad != 0 || n < 1000;
}
