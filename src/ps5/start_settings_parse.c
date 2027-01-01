// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "start_settings.h"

size_t start_settings_parse(const char* answer, size_t n, char* out, size_t room) {
  size_t put = 0, lines = 0;
  int client = 0;
  for (size_t at = 0; at < n;) {
    const char *line = answer + at, *end = memchr(line, '\n', n - at);
    size_t len = end ? (size_t)(end - line) : n - at;
    at += len + 1;
    if (len && line[len - 1] == '\r') --len;
    if (memchr(line, 0, len)) return 0;
    if (len == 21 && !memcmp(line, "binary_name=rs2client", 21)) client = 1;
    if (len < 7 || memcmp(line, "param=", 6)) continue;
    line += 6; len -= 6;
    const char* eq = memchr(line, '=', len);
    if (!eq || eq == line || put + len + 1 > room) return 0;
    memcpy(out + put, line, len);
    out[put + (size_t)(eq - line)] = '\n'; /* name and value on a line of their own */
    put += len;
    out[put++] = '\n';
    lines += 2;
  }
  return client && lines >= 40 ? put : 0;
}

/* https://<something>.runescape.com/..., nothing else */
static int from_jagex(const char* value, size_t len) {
  static const char home[] = ".runescape.com";
  size_t host = 8;
  if (len < 9 || strncasecmp(value, "https://", 8)) return 0;
  for (size_t i = 0; i < len; ++i) if ((unsigned char)value[i] <= ' ' || value[i] == '\\') return 0;
  while (host < len && !strchr("/?#", value[host])) {
    if (value[host] == '@' || value[host] == ':') return 0;
    ++host;
  }
  return host - 8 >= sizeof home && !strncasecmp(value + host - (sizeof home - 1), home, sizeof home - 1);
}

/* A line `name=value` that is there once, as text. */
static int field(const char* answer, size_t n, const char* name, char* out, size_t room) {
  size_t want = strlen(name);
  int found = 0;
  for (size_t at = 0; at < n;) {
    const char *line = answer + at, *end = memchr(line, '\n', n - at);
    size_t len = end ? (size_t)(end - line) : n - at;
    at += len + 1;
    if (len && line[len - 1] == '\r') --len;
    if (len <= want || memcmp(line, name, want) || line[want] != '=') continue;
    len -= want + 1;
    if (found++ || !len || len >= room || memchr(line + want + 1, 0, len)) return -1;
    memcpy(out, line + want + 1, len);
    out[len] = 0;
  }
  return found ? 0 : -1;
}
static int number(const char* t, uint32_t* out) {
  uint64_t v = 0;
  if (!*t || strlen(t) > 10) return -1;
  for (; *t; ++t) { if (*t < '0' || *t > '9') return -1; v = v * 10 + (uint64_t)(*t - '0'); }
  *out = (uint32_t)v;
  return v >> 32 ? -1 : 0;
}
int start_settings_offer(const char* answer, size_t n, struct client_offer* out) {
  char base[200], t[40];
  uint32_t size;
  memset(out, 0, sizeof *out);
  if (field(answer, n, "binary_count", t, sizeof t) || strcmp(t, "1") || field(answer, n, "download_name_0", t, sizeof t) || strcmp(t, "rs2client") ||
      field(answer, n, "download_crc_0", t, sizeof t) || number(t, &out->crc) || field(answer, n, "download", t, sizeof t) || number(t, &size) ||
      size < 1 << 20 || size > 200 << 20 || field(answer, n, "codebase", base, sizeof base) || !from_jagex(base, strlen(base)) ||
      base[strlen(base) - 1] != '/' || strpbrk(base, "?#")) return -1;
  out->size = size;
  snprintf(out->address, sizeof out->address, "%sclient?binaryType=4&fileName=rs2client&crc=%u", base, out->crc);
  return 0;
}

int start_settings_redirect(const char* headers, size_t n, char* url, size_t room) {
  static const char field[] = "location:";
  const char *value = NULL, *stop = NULL;
  for (size_t at = 0; at < n;) {
    const char *line = headers + at, *end = memchr(line, '\n', n - at);
    size_t len = end ? (size_t)(end - line) : n - at;
    at += len + 1;
    if (len < sizeof field || strncasecmp(line, field, sizeof field - 1)) continue;
    if (value) return -1; /* two of them: which one? */
    value = line + sizeof field - 1;
    stop = line + len;
  }
  if (!value) return -1;
  while (value < stop && (*value == ' ' || *value == '\t')) ++value;
  while (stop > value && (unsigned char)stop[-1] <= ' ') --stop;
  size_t len = (size_t)(stop - value);
  if (len >= room || !from_jagex(value, len)) return -1;
  memcpy(url, value, len);
  url[len] = 0;
  return 0;
}
