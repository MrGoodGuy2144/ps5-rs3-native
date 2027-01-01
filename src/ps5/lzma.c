// SPDX-License-Identifier: GPL-3.0-or-later
/* LZMA after the description in the LZMA specification (Igor Pavlov, public domain). The output is the dictionary. */
#include <string.h>
#include "lzma.h"

enum { HEADER = 13, LC_LP_MAX = 4 };
typedef uint16_t prob;
struct length { prob choice, choice2, low[16][8], mid[16][8], high[256]; };
struct state {
  const uint8_t *in, *end;
  uint32_t range, code;
  int bad; /* read past the end */
  prob literal[0x300 << LC_LP_MAX], match[12][16], rep[12], rep_g0[12], rep_g1[12], rep_g2[12], rep0_long[12][16], slot[4][64], special[128], align[16];
  struct length len, rep_len;
};

static void more(struct state* s) {
  if (s->range >= 1u << 24) return;
  s->range <<= 8;
  s->code <<= 8;
  if (s->in < s->end) s->code |= *s->in++;
  else s->bad = 1;
}
static unsigned bit(struct state* s, prob* p) {
  uint32_t bound;
  more(s);
  bound = (s->range >> 11) * *p;
  if (s->code < bound) { s->range = bound; *p = (prob)(*p + ((2048 - *p) >> 5)); return 0; }
  s->range -= bound;
  s->code -= bound;
  *p = (prob)(*p - (*p >> 5));
  return 1;
}
static unsigned tree(struct state* s, prob* p, int bits) {
  unsigned m = 1;
  for (int i = 0; i < bits; ++i) m = m << 1 | bit(s, p + m);
  return m - (1u << bits);
}
static unsigned backward(struct state* s, prob* p, int bits) { /* lowest bit first; p[1] is the first */
  unsigned m = 1, v = 0;
  for (int i = 0; i < bits; ++i) { unsigned b = bit(s, p + m); m = m << 1 | b; v |= b << i; }
  return v;
}
static unsigned direct(struct state* s, int bits) {
  unsigned v = 0;
  while (bits--) {
    more(s);
    s->range >>= 1;
    unsigned b = s->code >= s->range;
    if (b) s->code -= s->range;
    v = v << 1 | b;
  }
  return v;
}
static unsigned length(struct state* s, struct length* l, unsigned pos) {
  if (!bit(s, &l->choice)) return 2 + tree(s, l->low[pos], 3);
  if (!bit(s, &l->choice2)) return 10 + tree(s, l->mid[pos], 3);
  return 18 + tree(s, l->high, 8);
}

size_t lzma_size(const uint8_t* in, size_t n) {
  uint64_t size = 0;
  if (n < HEADER + 5 || in[0] >= 9 * 5 * 5) return 0;
  for (int i = 0; i < 8; ++i) size |= (uint64_t)in[5 + i] << 8 * i;
  return size >> 32 ? 0 : (size_t)size; /* all ones: not named */
}

int lzma_unpack(const uint8_t* in, size_t n, uint8_t* out, size_t size, size_t* done) {
  static struct state s;
  if (!size || lzma_size(in, n) != size) return -1;
  unsigned lc = in[0] % 9, lp = in[0] / 9 % 5, pb = in[0] / 45, st = 0;
  uint32_t r0 = 0, r1 = 0, r2 = 0, r3 = 0;
  size_t at = 0;
  if (lc + lp > LC_LP_MAX || in[HEADER]) return -1;
  s.in = in + HEADER + 5;
  s.end = in + n;
  s.range = ~0u;
  s.bad = 0;
  s.code = (uint32_t)in[HEADER + 1] << 24 | (uint32_t)in[HEADER + 2] << 16 | (uint32_t)in[HEADER + 3] << 8 | in[HEADER + 4];
  for (prob* p = s.literal; (char*)p < (char*)&s + sizeof s; ++p) *p = 1024;
  while (at < size && !s.bad) {
    unsigned pos = at & ((1u << pb) - 1), len;
    if (!(at & 0xffff)) __atomic_store_n(done, at, __ATOMIC_RELAXED);
    if (!bit(&s, &s.match[st][pos])) {
      unsigned before = at ? out[at - 1] : 0, m = 1;
      prob* p = s.literal + 0x300 * (((at & ((1u << lp) - 1)) << lc) + (before >> (8 - lc)));
      if (st >= 7) {
        unsigned old = out[at - r0 - 1];
        do {
          unsigned want = old >> 7 & 1, b;
          old <<= 1;
          b = bit(&s, p + ((1 + want) << 8) + m);
          m = m << 1 | b;
          if (want != b) break;
        } while (m < 0x100);
      }
      while (m < 0x100) m = m << 1 | bit(&s, p + m);
      out[at++] = (uint8_t)m;
      st = st < 4 ? 0 : st < 10 ? st - 3 : st - 6;
      continue;
    }
    if (bit(&s, &s.rep[st])) {
      if (!at) return -1;
      if (!bit(&s, &s.rep_g0[st])) {
        if (!bit(&s, &s.rep0_long[st][pos])) {
          if (r0 >= at) return -1;
          st = st < 7 ? 9 : 11;
          out[at] = out[at - r0 - 1];
          ++at;
          continue;
        }
      } else {
        uint32_t d;
        if (!bit(&s, &s.rep_g1[st])) d = r1;
        else {
          if (!bit(&s, &s.rep_g2[st])) d = r2;
          else { d = r3; r3 = r2; }
          r2 = r1;
        }
        r1 = r0;
        r0 = d;
      }
      len = length(&s, &s.rep_len, pos);
      st = st < 7 ? 8 : 11;
    } else {
      r3 = r2; r2 = r1; r1 = r0;
      len = length(&s, &s.len, pos);
      st = st < 7 ? 7 : 10;
      unsigned slot = tree(&s, s.slot[len < 6 ? len - 2 : 3], 6);
      if (slot < 4) r0 = slot;
      else {
        int bits = (int)(slot >> 1) - 1;
        r0 = (2 | (slot & 1)) << bits;
        if (slot < 14) r0 += backward(&s, s.special + r0 - slot, bits);
        else { r0 += direct(&s, bits - 4) << 4; r0 += backward(&s, s.align, 4); }
      }
      if (r0 == ~0u) return -1; /* an end mark before the end */
    }
    if (r0 >= at || len > size - at) return -1;
    for (const uint8_t* from = out + at - r0 - 1; len; --len) out[at++] = *from++;
  }
  __atomic_store_n(done, at, __ATOMIC_RELAXED);
  return at == size && !s.bad ? 0 : -1;
}

uint32_t crc32_more(uint32_t crc, const uint8_t* p, size_t n) {
  static uint32_t t[8][256];
  if (!t[0][1]) {
    for (uint32_t i = 0; i < 256; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); t[0][i] = c; }
    for (int j = 1; j < 8; ++j) for (int i = 0; i < 256; ++i) t[j][i] = t[j - 1][i] >> 8 ^ t[0][t[j - 1][i] & 255];
  }
  crc = ~crc;
  for (; n >= 8; n -= 8, p += 8) {
    uint32_t a, b;
    memcpy(&a, p, 4);
    memcpy(&b, p + 4, 4);
    a ^= crc;
    crc = t[7][a & 255] ^ t[6][a >> 8 & 255] ^ t[5][a >> 16 & 255] ^ t[4][a >> 24] ^ t[3][b & 255] ^ t[2][b >> 8 & 255] ^ t[1][b >> 16 & 255] ^ t[0][b >> 24];
  }
  while (n--) crc = crc >> 8 ^ t[0][(crc ^ *p++) & 255];
  return ~crc;
}
