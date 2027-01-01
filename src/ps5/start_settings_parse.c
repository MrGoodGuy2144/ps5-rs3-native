// SPDX-License-Identifier: GPL-3.0-or-later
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

int start_settings_redirect(const char* headers, size_t n, char* url, size_t room) {
  static const char field[] = "location:", home[] = ".runescape.com";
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
  size_t len = (size_t)(stop - value), host = 8;
  if (len >= room || len < 9 || strncasecmp(value, "https://", 8)) return -1;
  for (size_t i = 0; i < len; ++i) if ((unsigned char)value[i] <= ' ' || value[i] == '\\') return -1;
  while (host < len && !strchr("/?#", value[host])) {
    if (value[host] == '@' || value[host] == ':') return -1;
    ++host;
  }
  if (host - 8 < sizeof home || strncasecmp(value + host - (sizeof home - 1), home, sizeof home - 1)) return -1;
  memcpy(url, value, len);
  url[len] = 0;
  return 0;
}
