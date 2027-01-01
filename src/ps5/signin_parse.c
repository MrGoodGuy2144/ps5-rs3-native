// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdlib.h>
#include <string.h>
#include "signin_parse.h"

static uint32_t turn(uint32_t x, int n) { return x >> n | x << (32 - n); }
static void block(uint32_t h[8], const uint8_t* p) {
  static const uint32_t k[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t w[64], s[8];
  for (int i = 0; i < 16; ++i) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
  for (int i = 16; i < 64; ++i) w[i] = w[i - 16] + w[i - 7] + (turn(w[i - 15], 7) ^ turn(w[i - 15], 18) ^ w[i - 15] >> 3) + (turn(w[i - 2], 17) ^ turn(w[i - 2], 19) ^ w[i - 2] >> 10);
  memcpy(s, h, sizeof s);
  for (int i = 0; i < 64; ++i) {
    uint32_t a = s[7] + (turn(s[4], 6) ^ turn(s[4], 11) ^ turn(s[4], 25)) + ((s[4] & s[5]) ^ (~s[4] & s[6])) + k[i] + w[i];
    uint32_t b = (turn(s[0], 2) ^ turn(s[0], 13) ^ turn(s[0], 22)) + ((s[0] & s[1]) ^ (s[0] & s[2]) ^ (s[1] & s[2]));
    memmove(s + 1, s, 7 * sizeof *s);
    s[4] += a;
    s[0] = a + b;
  }
  for (int i = 0; i < 8; ++i) h[i] += s[i];
}
void sha256(const void* data, size_t n, uint8_t out[32]) {
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  const uint8_t* p = data;
  uint8_t last[128] = {0};
  size_t left = n % 64, size = left < 56 ? 64 : 128;
  for (size_t i = 0; i + 64 <= n; i += 64) block(h, p + i);
  if (left) memcpy(last, p + n - left, left);
  last[left] = 0x80;
  for (int i = 0; i < 8; ++i) last[size - 1 - (size_t)i] = (uint8_t)((uint64_t)n * 8 >> 8 * i);
  for (size_t i = 0; i < size; i += 64) block(h, last + i);
  for (int i = 0; i < 32; ++i) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

static const char letters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
void base64url(const uint8_t* in, size_t n, char* out) {
  uint32_t bits = 0;
  int have = 0;
  for (size_t i = 0; i < n; ++i) for (bits = bits << 8 | in[i], have += 8; have >= 6; have -= 6) *out++ = letters[bits >> (have - 6) & 63];
  if (have) *out++ = letters[bits << (6 - have) & 63];
  *out = 0;
}
long base64url_read(const char* in, size_t n, uint8_t* out, size_t room) {
  uint32_t bits = 0;
  int have = 0;
  size_t put = 0;
  for (size_t i = 0; i < n && in[i] != '='; ++i) {
    const char* at = in[i] ? strchr(letters, in[i]) : NULL;
    if (!at) return -1;
    bits = bits << 6 | (uint32_t)(at - letters);
    if ((have += 6) < 8) continue;
    have -= 8;
    if (put == room) return -1;
    out[put++] = (uint8_t)(bits >> have);
  }
  return (long)put;
}

static int hex(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
long address_value(const char* address, const char* name, char* out, size_t room) {
  const char* p = strpbrk(address, "?#");
  size_t want = strlen(name);
  long found = -1;
  if (!p || !room) return -1;
  for (++p; *p; p += strcspn(p, "&#"), p += *p != 0) {
    if (strncmp(p, name, want) || p[want] != '=') continue;
    if (found >= 0) return -1;
    size_t put = 0;
    for (const char* q = p + want + 1; *q && *q != '&' && *q != '#'; ++q) {
      int c = (unsigned char)*q;
      if (c == '+') c = ' ';
      if (c == '%') {
        int a = hex(q[1]), b = a < 0 ? -1 : hex(q[2]);
        if (b < 0) return -1;
        c = a << 4 | b;
        q += 2;
      }
      if (!c || put + 1 >= room) return -1;
      out[put++] = (char)c;
    }
    out[put] = 0;
    found = (long)put;
  }
  return found;
}
long address_escape(const char* in, char* out, size_t room) {
  size_t put = 0;
  for (; *in; ++in) {
    unsigned char c = (unsigned char)*in;
    int plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || strchr("-_.~", c);
    if (put + (plain ? 1 : 3) >= room) return -1;
    if (plain) out[put++] = (char)c;
    else { out[put++] = '%'; out[put++] = "0123456789ABCDEF"[c >> 4]; out[put++] = "0123456789ABCDEF"[c & 15]; }
  }
  if (put >= room) return -1;
  out[put] = 0;
  return (long)put;
}

/* ---- JSON: just enough to walk through it ---- */
struct text { const char *at, *end; };
static void space(struct text* t) { while (t->at < t->end && strchr(" \t\r\n", *t->at) && *t->at) ++t->at; }
static int take(struct text* t, char c) { space(t); return t->at < t->end && *t->at == c ? ++t->at, 1 : 0; }
/* Reads a string into out (may be NULL). Length, -1: broken, -2: does not fit (but read to its end). */
static long string(struct text* t, char* out, size_t room) {
  size_t put = 0;
  int full = 0;
  if (!take(t, '"')) return -1;
  while (t->at < t->end && *t->at != '"') {
    unsigned char b[4];
    int n = 1;
    unsigned c = (unsigned char)*t->at++;
    if (c < 32) return -1;
    b[0] = (unsigned char)c;
    if (c == '\\') {
      if (t->at == t->end) return -1;
      c = (unsigned char)*t->at++;
      if (!c || !strchr("\"\\/bfnrtu", (int)c)) return -1;
      if (c != 'u') b[0] = strchr("\"\\/", (int)c) ? (unsigned char)c : ' ';
      else {
        unsigned v[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
          for (int i = 0; i < 4; ++i, ++t->at) { int d = t->at < t->end ? hex(*t->at) : -1; if (d < 0) return -1; v[k] = v[k] << 4 | (unsigned)d; }
          if (k || v[0] < 0xd800 || v[0] > 0xdbff) break;
          if (t->end - t->at < 6 || t->at[0] != '\\' || t->at[1] != 'u') return -1;
          t->at += 2;
        }
        c = v[0];
        if (c >= 0xd800 && c <= 0xdbff) { if (v[1] < 0xdc00 || v[1] > 0xdfff) return -1; c = 0x10000 + ((c - 0xd800) << 10) + (v[1] - 0xdc00); }
        else if (c >= 0xdc00 && c <= 0xdfff) return -1;
        if (c < 32) c = ' ';
        if (c < 0x80) b[0] = (unsigned char)c;
        else if (c < 0x800) { b[0] = (unsigned char)(0xc0 | c >> 6); b[1] = (unsigned char)(0x80 | (c & 63)); n = 2; }
        else if (c < 0x10000) { b[0] = (unsigned char)(0xe0 | c >> 12); b[1] = (unsigned char)(0x80 | (c >> 6 & 63)); b[2] = (unsigned char)(0x80 | (c & 63)); n = 3; }
        else { b[0] = (unsigned char)(0xf0 | c >> 18); b[1] = (unsigned char)(0x80 | (c >> 12 & 63)); b[2] = (unsigned char)(0x80 | (c >> 6 & 63)); b[3] = (unsigned char)(0x80 | (c & 63)); n = 4; }
      }
    }
    if (!out) continue;
    if (put + (size_t)n >= room) full = 1;
    if (!full) { memcpy(out + put, b, (size_t)n); put += (size_t)n; }
  }
  if (t->at == t->end) return -1;
  ++t->at;
  if (out && room) out[full ? 0 : put] = 0;
  return full ? -2 : (long)put;
}
static int skip(struct text* t, int depth) { /* 1 if a whole value was there */
  space(t);
  if (t->at == t->end || depth > 30) return 0;
  char c = *t->at;
  if (c == '"') return string(t, NULL, 0) >= 0;
  if (c == '{' || c == '[') {
    char end = c == '{' ? '}' : ']';
    ++t->at;
    if (take(t, end)) return 1;
    do {
      if (c == '{') { space(t); if (string(t, NULL, 0) < 0 || !take(t, ':')) return 0; }
      if (!skip(t, depth + 1)) return 0;
    } while (take(t, ','));
    return take(t, end);
  }
  const char* from = t->at;
  while (t->at < t->end && ((*t->at >= 'a' && *t->at <= 'z') || (*t->at >= '0' && *t->at <= '9') || *t->at == '-' || *t->at == '+' || *t->at == '.' || *t->at == 'E')) ++t->at;
  return t->at > from;
}
long json_text(const char* json, size_t n, const char* name, char* out, size_t room) {
  struct text t = {json, json + n};
  char key[64];
  long found = -1;
  if (!take(&t, '{') || take(&t, '}')) return -1;
  do {
    space(&t);
    long k = string(&t, key, sizeof key);
    if (k == -1 || !take(&t, ':')) return -1;
    space(&t);
    if (k >= 0 && !strcmp(key, name) && t.at < t.end && *t.at == '"') { if ((found = string(&t, out, room)) < 0) return -1; }
    else if (!skip(&t, 0)) return -1;
  } while (take(&t, ','));
  return take(&t, '}') ? found : -1;
}
const char* json_element(const char* json, size_t n, size_t* at, size_t* length) {
  struct text t = {json + *at, json + n};
  if (!take(&t, *at ? ',' : '[')) return NULL;
  space(&t);
  const char* from = t.at;
  if (!skip(&t, 0)) return NULL;
  *at = (size_t)(t.at - json);
  *length = (size_t)(t.at - from);
  return from;
}
long token_text(const char* token, const char* name, char* out, size_t room) {
  const char *a = strchr(token, '.'), *b = a ? strchr(a + 1, '.') : NULL;
  if (!b) return -1;
  size_t n = (size_t)(b - a - 1);
  uint8_t* text = malloc(n + 1);
  if (!text) return -1;
  long size = base64url_read(a + 1, n, text, n + 1), got = size < 0 ? -1 : json_text((char*)text, (size_t)size, name, out, room);
  memset(text, 0, n + 1);
  free(text);
  return got;
}
