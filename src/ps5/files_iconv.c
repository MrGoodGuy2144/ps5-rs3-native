// SPDX-License-Identifier: GPL-3.0-or-later
/* iconv for UTF-8/16/32, UCS-2/4, WCHAR_T, ASCII and the 8-bit character sets of
 * musl's tables (ISO 8859, Windows, KOI8, some DOS). No Asian multibyte sets. */
#include "files_internal.h"

enum { UTF8 = 1, UTF16, UTF16LE, UTF16BE, UTF32, UTF32LE, UTF32BE, UCS2LE, UCS2BE, ASCII, TABLE };
static const unsigned char pages[] =
#include "../../third_party/musl/codepages.h"
;
static const uint16_t legacy[] = {
#include "../../third_party/musl/legacychars.h"
};
/* names in lower case without punctuation */
static const struct { const char* name; int type; } plain[] = {
  {"utf8", UTF8}, {"utf16", UTF16}, {"utf16le", UTF16LE}, {"utf16be", UTF16BE}, {"utf32", UTF32}, {"utf32le", UTF32LE}, {"utf32be", UTF32BE},
  {"ucs2", UCS2LE}, {"iso10646ucs2", UCS2LE}, {"ucs2le", UCS2LE}, {"ucs2be", UCS2BE}, {"unicodelittle", UCS2LE}, {"unicodebig", UCS2BE},
  {"ucs4", UTF32BE}, {"iso10646ucs4", UTF32BE}, {"iso10646", UTF32BE}, {"ucs4be", UTF32BE}, {"ucs4le", UTF32LE}, {"wchart", UTF32LE}, {"internal", UTF32LE},
  {"ascii", ASCII}, {"usascii", ASCII}, {"us", ASCII}, {"ansix341968", ASCII}, {"ansix34", ASCII}, {"iso646us", ASCII}, {"646", ASCII}, {"cp367", ASCII}, {"ibm367", ASCII},
};
/* other names -> the name in musl's table */
static const char* const alias[][2] = {
  {"l1", "latin1"}, {"88591", "latin1"}, {"cp819", "latin1"}, {"ibm819", "latin1"}, {"iso885911987", "latin1"}, {"l2", "iso88592"}, {"latin2", "iso88592"},
  {"l3", "iso88593"}, {"latin3", "iso88593"}, {"l4", "iso88594"}, {"latin4", "iso88594"}, {"cyrillic", "iso88595"}, {"arabic", "iso88596"},
  {"greek", "iso88597"}, {"hebrew", "iso88598"}, {"l5", "iso88599"}, {"latin5", "iso88599"}, {"l6", "iso885910"}, {"latin6", "iso885910"},
  {"l7", "iso885913"}, {"latin7", "iso885913"}, {"l8", "iso885914"}, {"latin8", "iso885914"}, {"l9", "iso885915"}, {"latin9", "iso885915"},
  {"l10", "iso885916"}, {"latin10", "iso885916"}, {"msansi", "cp1252"}, {"msee", "cp1250"}, {"mscyrl", "cp1251"}, {"msgreek", "cp1253"},
  {"msturk", "cp1254"}, {"mshebr", "cp1255"}, {"msarab", "cp1256"}, {"winbaltrim", "cp1257"}, {"ibm437", "cp437"}, {"437", "cp437"}, {"ibm850", "cp850"}, {"850", "cp850"},
  {"ibm866", "cp866"}, {"866", "cp866"},
};
struct side { int type; int low; const unsigned char* map; }; /* low: bytes below it stand for themselves */
struct conv { struct side from, to; int translit, ignore, bom_done, order; };
#define BAD ((struct conv*)-1)

static unsigned table_char(const struct side* s, unsigned c) { /* packed 10-bit indices, as in musl's legacy_map() */
  if (c < (unsigned)s->low) return c;
  unsigned x = c - (unsigned)s->low;
  x = (unsigned)(s->map[x * 5 / 4] >> 2 * x % 8 | s->map[x * 5 / 4 + 1] << (8 - 2 * x % 8)) & 1023;
  return x < 256 ? x : legacy[x - 256];
}
static int find(const char* name, struct side* s) {
  char key[40];
  size_t n = 0;
  for (; *name && !(name[0] == '/' && name[1] == '/'); ++name) {
    char c = (char)c_lower(*name);
    if (c_isdigit(c) || (unsigned)c - 'a' < 26) { if (n == sizeof key - 1) return -1; key[n++] = c; }
  }
  key[n] = 0;
  if (!n) { s->type = files_is_utf8() ? UTF8 : ASCII; return 0; } /* the locale's set */
  for (size_t i = 0; i < sizeof plain / sizeof *plain; ++i) if (!ps5_strcmp(plain[i].name, key)) { s->type = plain[i].type; return 0; }
  const char* want = key;
  for (size_t i = 0; i < sizeof alias / sizeof *alias; ++i) if (!ps5_strcmp(alias[i][0], key)) want = alias[i][1];
  for (const unsigned char* p = pages; *p;) { /* names, "", number of plain quads, packed table */
    int hit = 0;
    for (; *p; p += ps5_strlen((const char*)p) + 1) hit |= !ps5_strcmp((const char*)p, want);
    ++p;
    if (hit) { s->type = TABLE; s->low = 4 * *p; s->map = p + 1; return 0; }
    p += 1 + (64 - *p) * 5;
  }
  return -1;
}
void* ps5_iconv_open(const char* to, const char* from) {
  struct conv c = {0};
  if (find(to, &c.to) || find(from, &c.from)) {
    core_log("iconv: no conversion from \"%.40s\" to \"%.40s\"", from, to);
    g_errno = LINUX_EINVAL;
    return BAD;
  }
  for (const char* p = to; (p = ps5_strstr(p, "//")); p += 2) {
    if (!ps5_strncasecmp(p, "//TRANSLIT", 10)) c.translit = 1;
    if (!ps5_strncasecmp(p, "//IGNORE", 8)) c.ignore = 1;
  }
  struct conv* cd = ps5_malloc(sizeof *cd);
  if (!cd) return BAD;
  *cd = c;
  return cd;
}
int ps5_iconv_close(struct conv* cd) {
  if (!cd || cd == BAD) { g_errno = LINUX_EBADF; return -1; }
  ps5_free(cd);
  return 0;
}

static unsigned get16(const uint8_t* s, int big) { return big ? (unsigned)(s[0] << 8 | s[1]) : (unsigned)(s[1] << 8 | s[0]); }
static uint32_t get32(const uint8_t* s, int big) { return big ? get16(s, 1) << 16 | get16(s + 2, 1) : get16(s + 2, 0) << 16 | get16(s, 0); }
static void put16(uint8_t* s, unsigned c, int big) { s[big ? 0 : 1] = (uint8_t)(c >> 8); s[big ? 1 : 0] = (uint8_t)c; }
static void put32(uint8_t* s, uint32_t c, int big) { put16(s + (big ? 0 : 2), c >> 16, big); put16(s + (big ? 2 : 0), c & 0xffff, big); }

/* Length of the next character, 0 = incomplete, -1 = invalid. */
static int decode(const struct side* from, int type, const uint8_t* s, size_t n, uint32_t* c) {
  switch (type) {
    case UTF8: return utf8_decode(c, s, n);
    case ASCII: *c = *s; return *s < 128 ? 1 : -1;
    case TABLE: *c = table_char(from, *s); return *c || !*s ? 1 : -1;
    case UTF32LE: case UTF32BE:
      if (n < 4) return 0;
      *c = get32(s, type == UTF32BE);
      return *c < 0x110000 && *c - 0xd800 >= 0x800 ? 4 : -1;
    default: { /* 16-bit units */
      int big = type == UTF16BE || type == UCS2BE;
      if (n < 2) return 0;
      *c = get16(s, big);
      if (*c - 0xd800 >= 0x800) return 2;
      if (type == UCS2LE || type == UCS2BE || *c >= 0xdc00) return -1;
      if (n < 4) return 0;
      unsigned d = get16(s + 2, big);
      if (d - 0xdc00 >= 0x400) return -1;
      *c = 0x10000 + ((*c - 0xd800) << 10) + (d - 0xdc00);
      return 4;
    }
  }
}
/* Bytes written to b, 0 = this set does not have the character. */
static int encode(const struct side* to, uint8_t b[8], uint32_t c) {
  switch (to->type) {
    case UTF8: return utf8_encode(b, c);
    case ASCII: *b = (uint8_t)c; return c < 128;
    case TABLE:
      if (c < (unsigned)to->low) { *b = (uint8_t)c; return 1; }
      for (unsigned i = (unsigned)to->low; i < 256; ++i) if (table_char(to, i) == c) { *b = (uint8_t)i; return 1; }
      return 0;
    case UTF32: case UTF32LE: put32(b, c, 0); return 4;
    case UTF32BE: put32(b, c, 1); return 4;
    default: {
      int big = to->type == UTF16BE || to->type == UCS2BE;
      if (c < 0x10000) { put16(b, c, big); return 2; }
      if (to->type == UCS2LE || to->type == UCS2BE) return 0;
      put16(b, 0xd800 + ((c - 0x10000) >> 10), big);
      put16(b + 2, 0xdc00 + (c & 0x3ff), big);
      return 4;
    }
  }
}
/* A similar text in ASCII for //TRANSLIT, "?" when there is none. */
static const char* similar(uint32_t c) {
  static const struct { uint16_t c; char s[5]; } t[] = {
    {0xa0, " "}, {0xa9, "(C)"}, {0xab, "<<"}, {0xad, "-"}, {0xae, "(R)"}, {0xb5, "u"}, {0xb8, ","}, {0xbb, ">>"}, {0xc6, "AE"}, {0xd7, "x"},
    {0xdf, "ss"}, {0xe6, "ae"}, {0x152, "OE"}, {0x153, "oe"}, {0x2002, " "}, {0x2003, " "}, {0x2009, " "}, {0x2010, "-"}, {0x2011, "-"}, {0x2012, "-"},
    {0x2013, "-"}, {0x2014, "-"}, {0x2015, "-"}, {0x2018, "'"}, {0x2019, "'"}, {0x201a, ","}, {0x201b, "'"}, {0x201c, "\""}, {0x201d, "\""}, {0x201e, ",,"},
    {0x2020, "+"}, {0x2022, "o"}, {0x2026, "..."}, {0x2039, "<"}, {0x203a, ">"}, {0x20ac, "EUR"}, {0x2122, "TM"}};
  for (size_t i = 0; i < sizeof t / sizeof *t; ++i) if (t[i].c == c) return t[i].s;
  return "?";
}

size_t ps5_iconv(struct conv* cd, char** restrict in, size_t* restrict inleft, char** restrict out, size_t* restrict outleft) {
  if (!cd || cd == BAD) { g_errno = LINUX_EBADF; return (size_t)-1; }
  if (!in || !*in) { cd->bom_done = 0; cd->order = 0; return 0; } /* back to the start; no set here needs closing bytes */
  size_t changed = 0;
  int dropped = 0;
  const int unit_out = cd->to.type == UTF32 || cd->to.type == UTF32LE || cd->to.type == UTF32BE ? 4 : cd->to.type >= UTF16 && cd->to.type <= UCS2BE ? 2 : 1;
  while (*inleft) {
    const uint8_t* s = (const uint8_t*)*in;
    int type = cd->from.type;
    if (type == UTF16 || type == UTF32) { /* a byte order mark decides; without one this machine's order */
      if (!cd->order) {
        size_t unit = type == UTF16 ? 2 : 4;
        if (*inleft < unit) { g_errno = LINUX_EINVAL; return (size_t)-1; }
        uint32_t le = type == UTF16 ? get16(s, 0) : get32(s, 0), be = type == UTF16 ? get16(s, 1) : get32(s, 1);
        cd->order = be == 0xfeff ? 2 : 1;
        if (be == 0xfeff || le == 0xfeff) { *in += unit; *inleft -= unit; continue; }
      }
      type += cd->order; /* ..LE, ..BE follow in the enum */
    }
    uint32_t c = 0;
    int len = decode(&cd->from, type, s, *inleft, &c);
    if (!len) { g_errno = LINUX_EINVAL; return (size_t)-1; }
    if (len < 0) {
      if (!cd->ignore) { g_errno = LINUX_EILSEQ; return (size_t)-1; }
      len = type == UTF8 || type == ASCII || type == TABLE ? 1 : type == UTF32LE || type == UTF32BE ? 4 : 2;
      if ((size_t)len > *inleft) len = (int)*inleft;
      *in += len;
      *inleft -= (size_t)len;
      dropped = 1;
      continue;
    }
    if (!cd->bom_done && (cd->to.type == UTF16 || cd->to.type == UTF32)) { /* the byte order mark goes first, whatever follows */
      if (*outleft < (size_t)unit_out) { g_errno = LINUX_E2BIG; return (size_t)-1; }
      encode(&cd->to, (uint8_t*)*out, 0xfeff);
      *out += unit_out;
      *outleft -= (size_t)unit_out;
      cd->bom_done = 1;
    }
    uint8_t b[32];
    if (*outleft < (size_t)unit_out) { g_errno = LINUX_E2BIG; return (size_t)-1; }
    int k = encode(&cd->to, b, c), replaced = 0;
    if (!k && cd->translit) {
      const char* p = similar(c);
      for (; *p; ++p) k += encode(&cd->to, b + k, (uint8_t)*p);
      replaced = 1;
    }
    if (!k) {
      if (!cd->ignore) { g_errno = LINUX_EILSEQ; return (size_t)-1; }
      dropped = 1;
    }
    if ((size_t)k > *outleft) { g_errno = LINUX_E2BIG; return (size_t)-1; }
    ps5_memcpy(*out, b, (size_t)k);
    *out += k;
    *outleft -= (size_t)k;
    *in += len;
    *inleft -= (size_t)len;
    changed += (size_t)replaced;
  }
  if (dropped) { g_errno = LINUX_EILSEQ; return (size_t)-1; } /* glibc reports it after converting everything */
  return changed;
}
