// SPDX-License-Identifier: GPL-3.0-or-later
/* Segments are laid out for 4 KB pages; with 16 KB pages two segments can share
 * a page, which then needs the rights of both. */
#include "loader.h"

size_t pp_compute(const pp_range* r, size_t n, const pp_range* relro,
                  uint64_t page, uint8_t* prot, size_t npages) {
  size_t conflicts = 0;
  for (size_t i = 0; i < npages; ++i) {
    uint64_t ps = i * page, pe = ps + page;
    int p = 0;
    for (size_t k = 0; k < n; ++k) {
      uint64_t s = r[k].start > ps ? r[k].start : ps, e = r[k].end < pe ? r[k].end : pe;
      if (s >= e) continue;
      int q = r[k].prot;
      if ((q & PP_W) && relro && relro->start <= s && e <= relro->end) q &= ~PP_W;
      p |= q;
    }
    prot[i] = (uint8_t)p;
    if ((p & PP_W) && (p & PP_X)) ++conflicts;
  }
  return conflicts;
}
