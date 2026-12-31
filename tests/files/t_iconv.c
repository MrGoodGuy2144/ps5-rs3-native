// SPDX-License-Identifier: GPL-3.0-or-later
#include "t.h"
#include <iconv.h>
void* ps5_iconv_open(const char*, const char*);
size_t ps5_iconv(void*, char**, size_t*, char**, size_t*);
int ps5_iconv_close(void*);
/* Only sets that this PC's glibc has too; a different table entry shows up in one(). */
static const char* const sets[] = {"UTF-8", "UTF-16LE", "UTF-16BE", "UTF-16", "UTF-32LE", "UTF-32BE", "UTF-32", "UCS-4LE", "UCS-4BE", "WCHAR_T", "UCS-2LE", "UCS-2BE", "ASCII", "ISO-8859-1", "ISO-8859-2", "ISO-8859-5", "ISO-8859-7", "ISO-8859-9", "ISO-8859-15", "KOI8-R", "KOI8-U", "CP1250", "CP1251", "CP1252", "CP1253", "CP1254", "CP1257", "LATIN1", "windows-1252"};
#define N (sizeof sets / sizeof *sets)
static void one(const char* to, const char* from, const char* in, size_t n, size_t room) {
  static char a[4096], b[4096];
  iconv_t g = iconv_open(to, from);
  void* o = ps5_iconv_open(to, from);
  if (g == (iconv_t)-1) { CHECK(o != (void*)-1 || GERR == EINVAL); return; }
  CHECK(o != (void*)-1, "no %s to %s", from, to);
  if (o == (void*)-1) { iconv_close(g); return; }
  char *i1 = (char*)in, *i2 = (char*)in, *o1 = a, *o2 = b;
  size_t n1 = n, n2 = n, r1 = room, r2 = room;
  errno = GERR = 0;
  size_t x = iconv(g, &i1, &n1, &o1, &r1), y = ps5_iconv(o, &i2, &n2, &o2, &r2);
  CHECK((x == (size_t)-1) == (y == (size_t)-1) && (errno == GERR || (n1 < 4 && errno == E2BIG && GERR == EINVAL)) /* both are true */ && i1 == i2 && r1 == r2 && !memcmp(a, b, room - r1), "%s -> %s, %zu bytes, first %02x %02x %02x %02x, room %zu: errno %d used %td made %zu, ours errno %d used %td made %zu", from, to, n, in[0] & 255, n > 1 ? in[1] & 255 : 0, n > 2 ? in[2] & 255 : 0, n > 3 ? in[3] & 255 : 0, room, errno, i1 - in, room - r1, GERR, i2 - in, room - r2);
  iconv_close(g);
  ps5_iconv_close(o);
}
int main(void) {
  char in[600], text[600];
  for (size_t s = 0; s < N; ++s) for (int c = 0; c < 256; ++c) {
    if ((!s && c >= 0xf5) || (c && !strcmp(sets[s], "UCS-4BE"))) continue; /* glibc takes numbers above 0x10ffff here */
    in[0] = (char)c; in[1] = in[2] = in[3] = 0; one("UTF-8", sets[s], in, strstr(sets[s], "32") || strstr(sets[s], "UCS-4") || *sets[s] == 'W' ? 4 : strstr(sets[s], "16") || strstr(sets[s], "UCS-2") ? 2 : 1, 64); }
  for (int i = 0; i < 60000; ++i) { /* valid text of every kind, sometimes cut or damaged, sometimes too little room */
    const char *from = sets[rnd() % N], *to = sets[rnd() % N];
    uint32_t wide[40];
    int n = (int)(rnd() % 40);
    uint32_t top = (uint32_t[]){0x80, 0x100, 0x500, 0xd800, 0x110000}[rnd() % 5];
    for (int k = 0; k < n; ++k) do wide[k] = 1 + (uint32_t)(rnd() % (top - 1)); while (wide[k] - 0xd800 < 0x800 || wide[k] == 0xfeff || wide[k] == 0xfffe || (wide[k] >= 0xe0000 && wide[k] < 0xe0080));
    iconv_t c = iconv_open(from, "UTF-32LE");
    char *p = (char*)wide, *q = text;
    size_t left = (size_t)n * 4, room = sizeof text;
    while (left && iconv(c, &p, &left, &q, &room) == (size_t)-1 && errno == EILSEQ) { p += 4; left -= 4; }
    iconv_close(c);
    size_t len = sizeof text - room;
    if (!len) continue; /* glibc then sometimes writes a byte order mark */
    if (rnd() % 4 == 0) --len;
    if (len && rnd() % 8 == 0 && !strstr(from, "8859-1") && !strstr(from, "UTF-32") && !strstr(from, "UCS-4") && *from != 'W' && strcmp(from, "UTF-8")) text[rnd() % len] ^= (char)(1 << rnd() % 8);
    one(to, from, text, len, rnd() % 3 ? 1000 : rnd() % 100);
  }
  GERR = 0; CHECK(ps5_iconv_open("UTF-8", "no-such-set") == (void*)-1 && GERR == EINVAL);
  void* t = ps5_iconv_open("ASCII//TRANSLIT", "UTF-8"); char *p = "caf\xe2\x80\x99s \xe2\x82\xac" "5 \xe2\x80\xa6", *q = text; size_t l = strlen(p), r = 100;
  CHECK(ps5_iconv(t, &p, &l, &q, &r) != (size_t)-1 && r == 86 && !memcmp(text, "caf's EUR5 ...", 14)); ps5_iconv_close(t);
  t = ps5_iconv_open("ASCII//IGNORE", "UTF-8"); p = "a\xc3\xa9z"; q = text; l = 4; r = 100; GERR = 0; CHECK(ps5_iconv(t, &p, &l, &q, &r) == (size_t)-1 && GERR == EILSEQ && r == 98 && !memcmp(text, "az", 2)); ps5_iconv_close(t);
  return done("iconv");
}
