// SPDX-License-Identifier: GPL-3.0-or-later
/* Wide characters and multibyte strings, UTF-8 and C locale. The character
 * classes come from musl's tables. */
#include "files_internal.h"

/* As glibc, except that it also takes the old 5 and 6 byte forms and numbers above
 * 0x10ffff, which are no characters; here they are errors. 0 = more bytes needed. */
int utf8_decode(uint32_t* wc, const unsigned char* s, size_t n) {
  if (!n) return 0;
  uint32_t c = s[0];
  if (c < 0x80) { *wc = c; return 1; }
  int len = c >= 0xc2 && c < 0xe0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
  if (!len) return -1;
  c &= 0x7fu >> len;
  for (int i = 1; i < len; ++i) {
    if ((size_t)i >= n) return 0;
    if ((s[i] & 0xc0) != 0x80) return -1;
    c = c << 6 | (s[i] & 0x3f);
  }
  if ((len == 3 && (c < 0x800 || (c >= 0xd800 && c < 0xe000))) || (len == 4 && (c < 0x10000 || c >= 0x110000))) return -1;
  *wc = c;
  return len;
}
int utf8_encode(unsigned char* s, uint32_t c) {
  if (c < 0x80) { s[0] = (uint8_t)c; return 1; }
  if (c < 0x800) { s[0] = (uint8_t)(0xc0 | c >> 6); s[1] = 0x80 | (c & 63); return 2; }
  if (c >= 0xd800 && c < 0xe000) return 0;
  if (c < 0x10000) { s[0] = (uint8_t)(0xe0 | c >> 12); s[1] = 0x80 | (c >> 6 & 63); s[2] = 0x80 | (c & 63); return 3; }
  if (c < 0x110000) { s[0] = (uint8_t)(0xf0 | c >> 18); s[1] = 0x80 | (c >> 12 & 63); s[2] = 0x80 | (c >> 6 & 63); s[3] = 0x80 | (c & 63); return 4; }
  return 0;
}

/* The state holds the bytes of an unfinished character: count of them, bytes in value. */
static size_t decode(int32_t* out, const char* s, size_t n, linux_mbstate* st) {
  uint32_t c;
  if (!files_is_utf8()) {
    if (!n) return (size_t)-2;
    if ((uint8_t)*s > 127) { g_errno = LINUX_EILSEQ; return (size_t)-1; }
    if (out) *out = *s;
    return *s != 0;
  }
  if (!st->count && n && (uint8_t)*s < 128) { if (out) *out = *s; return *s != 0; }
  uint8_t b[8];
  size_t had = (size_t)(st->count & 3), have = had, take = 0;
  ps5_memcpy(b, &st->value, 4);
  int len = 0;
  while (!len && take < n) { b[have++] = (uint8_t)s[take++]; len = utf8_decode(&c, b, have); } /* never reads past the character */
  if (len < 0) { g_errno = LINUX_EILSEQ; return (size_t)-1; }
  if (!len) { st->count = (int)have; ps5_memcpy(&st->value, b, 4); return (size_t)-2; }
  st->count = 0;
  st->value = 0;
  if (out) *out = (int32_t)c;
  return c ? (size_t)len - had : 0;
}
enum { MB_RTOWC, MB_SRTOWCS, MB_SNRTOWCS };
static linux_mbstate* state(void* st, int own) { return st ? st : &files_scratch()->mb[own]; }

size_t ps5_mbrtowc(int32_t* restrict out, const char* restrict s, size_t n, void* restrict stp) {
  linux_mbstate* st = state(stp, MB_RTOWC);
  return s ? decode(out, s, n, st) : decode(NULL, "", 1, st);
}
size_t ps5_wcrtomb(char* restrict s, int32_t wc, void* restrict st) {
  if (st) *(linux_mbstate*)st = (linux_mbstate){0};
  if (!s) return 1;
  if (!files_is_utf8() && (uint32_t)wc >> 7 == 0xe0000 >> 7) return 0; /* glibc drops Unicode's "tag" characters */
  int n = files_is_utf8() ? utf8_encode((unsigned char*)s, (uint32_t)wc) : (uint32_t)wc < 128 ? (*s = (char)wc, 1) : 0;
  if (!n) { g_errno = LINUX_EILSEQ; return (size_t)-1; }
  return (size_t)n;
}
size_t ps5_mbsnrtowcs(int32_t* restrict d, const char** restrict src, size_t nms, size_t len, void* restrict stp) {
  linux_mbstate tmp, *st = state(stp, MB_SNRTOWCS);
  const char *s = *src, *end = nms > SIZE_MAX - (uintptr_t)s ? (const char*)SIZE_MAX : s + nms;
  if (!d) { tmp = *st; st = &tmp; len = SIZE_MAX; } /* only counting: nothing changes */
  size_t made = 0;
  while (made < len && s < end) {
    int32_t c;
    size_t left = (size_t)(end - s), n = decode(&c, s, left < 4 ? left : 4, st);
    if (n == (size_t)-1) { if (d) *src = s; return n; }
    if (n == (size_t)-2) { s += left < 4 ? left : 4; continue; } /* the state keeps the rest */
    if (d) d[made] = c;
    if (!c) { if (d) *src = NULL; return made; }
    s += n;
    ++made;
  }
  if (d) *src = s;
  return made;
}
size_t ps5_mbsrtowcs(int32_t* restrict d, const char** restrict src, size_t len, void* restrict st) {
  return ps5_mbsnrtowcs(d, src, SIZE_MAX, len, state(st, MB_SRTOWCS));
}
size_t ps5_wcsnrtombs(char* restrict d, const int32_t** restrict src, size_t nwc, size_t len, void* restrict st) {
  const int32_t* s = *src;
  size_t made = 0;
  char b[8];
  (void)st;
  for (; nwc; --nwc, ++s) {
    if (d && made == len) break; /* full: the next character is not looked at */
    size_t n = ps5_wcrtomb(b, *s, NULL);
    if (n == (size_t)-1) { if (d) *src = s; return n; }
    if (d) {
      if (n > len - made) break;
      ps5_memcpy(d + made, b, n);
    }
    if (!*s) { if (d) *src = NULL; return made; }
    made += n;
  }
  if (d) *src = s;
  return made;
}
uint32_t ps5_btowc(int c) { return c >= 0 && c < 128 ? (uint32_t)c : LINUX_WEOF; }
int ps5_wctob(uint32_t c) { return c < 128 ? (int)c : LINUX_EOF; }

/* ---- classes ---- */
static const unsigned char alpha_table[] = {
#include "../../third_party/musl/alpha.h"
};
static const unsigned char punct_table[] = {
#include "../../third_party/musl/punct.h"
};
#include "../../third_party/musl/casemap.h"

static int in_table(const unsigned char* t, uint32_t c) { return c < 0x20000 && (t[t[c >> 8] * 32 + ((c & 255) >> 3)] >> (c & 7) & 1); }
static int is_alpha(uint32_t c) { return in_table(alpha_table, c) || (c >= 0x20000 && c < 0x2fffe); }
static int is_space(uint32_t c) {
  return c == ' ' || c - 9 < 5 || c == 0x1680 || (c - 0x2000 < 11 && c != 0x2007) || c - 0x2028 < 2 || c == 0x205f || c == 0x3000;
}
static int is_cntrl(uint32_t c) { return c < 32 || c - 0x7f < 33 || c - 0x2028 < 2; }
static int is_print(uint32_t c) {
  return c < 0xff ? ((c + 1) & 0x7f) >= 0x21 : (c < 0x2028 || c - 0x202a < 0xd800 - 0x202a || c - 0xe000 < 0xfff9 - 0xe000) ? 1 :
         c - 0xfffc <= 0x10ffff - 0xfffc && (c & 0xfffe) != 0xfffe;
}
/* musl's casemap() (towctrans.c): dir 0 = to lower, 1 = to upper. */
static uint32_t casemap(uint32_t c, int dir) {
  static const int mult[] = {2048, 342, 57};
  const uint32_t whole = c;
  if (c >= 0x20000) return c;
  const unsigned b = c >> 8;
  c &= 255;
  unsigned v = tab[tab[b] * 86 + c / 3];
  v = (v * (unsigned)mult[c % 3] >> 11) % 6;
  int r = rules[rulebases[b] + v], type = r & 255, delta = r >> 8;
  if (type < 2) return whole + (uint32_t)(delta & -(type ^ dir));
  unsigned n = (unsigned)delta & 255, base = (unsigned)delta >> 8;
  while (n) { /* the exceptions of this block, sorted */
    const unsigned mid = exceptions[base + n / 2][0];
    if (mid == c) {
      r = rules[exceptions[base + n / 2][1]];
      type = r & 255;
      delta = r >> 8;
      if (type < 2) return whole + (uint32_t)(delta & -(type ^ dir));
      return whole + (dir ? -1u : 1u); /* the four title case letters */
    }
    if (mid > c) n /= 2;
    else { base += n / 2; n -= n / 2; }
  }
  return whole;
}
static uint32_t ascii_or(uint32_t c, void* l, int dir) {
  if (c < 128) return dir ? (c - 'a' < 26 ? c - 32 : c) : (c - 'A' < 26 ? c + 32 : c);
  return files_locale_is_utf8(l) ? casemap(c, dir) : c;
}
uint32_t ps5___towlower_l(uint32_t c, void* l) { return ascii_or(c, l, 0); }
uint32_t ps5___towupper_l(uint32_t c, void* l) { return c == 0xdf ? c /* no single capital in glibc */ : ascii_or(c, l, 1); }

/* wctype_t: 1 + position in this list */
uint64_t ps5___wctype_l(const char* name, void* l) {
  static const char names[][7] = {"alnum", "alpha", "blank", "cntrl", "digit", "graph", "lower", "print", "punct", "space", "upper", "xdigit"};
  (void)l;
  for (unsigned i = 0; i < 12; ++i) if (!ps5_strcmp(name, names[i])) return i + 1;
  return 0;
}
int ps5___iswctype_l(uint32_t c, uint64_t type, void* l) {
  if (c >= 128 && !files_locale_is_utf8(l)) return 0;
  switch (type) {
    case 1: return c - '0' < 10 || is_alpha(c);
    case 2: return is_alpha(c);
    case 3: return c == 9 || (is_space(c) && c - 9 >= 5 && c - 0x2028 >= 2);
    case 4: return is_cntrl(c);
    case 5: return c - '0' < 10;
    case 6: return !is_space(c) && is_print(c);
    case 7: return casemap(c, 1) != c || c == 0xaa || c == 0xba;
    case 8: return is_print(c);
    case 9: return in_table(punct_table, c);
    case 10: return is_space(c);
    case 11: return casemap(c, 0) != c;
    case 12: return c - '0' < 10 || (c | 32) - 'a' < 6;
  }
  return 0;
}
