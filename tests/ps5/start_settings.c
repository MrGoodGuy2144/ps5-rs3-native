// SPDX-License-Identifier: GPL-3.0-or-later
/* sources: src/ps5/start_settings_parse.c */
#include <stdio.h>
#include <string.h>
#include "start_settings.h"
static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL start settings: %s\n", #x); bad = 1; } } while (0)
static int go(const char* h, char* u) { return start_settings_redirect(h, strlen(h), u, 200); }
int main(void) {
  static char a[9000], out[9000];
  char u[200];
  int n = sprintf(a, "title=RuneScape\r\nbinary_name=rs2client\r\nmsg=x=param=1\n");
  for (int i = 0; i < 20; ++i) n += sprintf(a + n, "param=%d=v%d=\xe9=\n", i, i);
  n += sprintf(a + n, "param=99=");
  size_t got = start_settings_parse(a, (size_t)n, out, sizeof out);
  CHECK(got && !memcmp(out, "0\nv0=\xe9=\n1\nv1=", 13));
  CHECK(got > 4 && !memcmp(out + got - 4, "99\n\n", 4)); /* an empty value keeps its line */
  CHECK(!start_settings_parse(a, (size_t)n, out, 50));
  CHECK(!start_settings_parse(a, 100, out, sizeof out));
  CHECK(!start_settings_parse("<html>", 6, out, sizeof out));
  a[20] = 'X'; /* another program's settings */
  CHECK(!start_settings_parse(a, (size_t)n, out, sizeof out));
  CHECK(!go("HTTP/1.1 302\r\nLocation: https://world70.runescape.com/jav_config.ws?a=1&b=2\r\n\r\n", u) && !strcmp(u, "https://world70.runescape.com/jav_config.ws?a=1&b=2"));
  CHECK(go("Location: http://world70.runescape.com/x\r\n", u));
  CHECK(go("Location: https://evilrunescape.com/x\r\n", u));
  CHECK(go("Location: https://a.runescape.com.evil.org/x\r\n", u));
  CHECK(go("Location: https://a.runescape.com@evil.org/x\r\n", u));
  CHECK(go("Location: https://evil.org/.runescape.com\r\n", u));
  CHECK(go("Location: https://a.runescape.com/\r\nLocation: https://b.runescape.com/\r\n", u));
  CHECK(go("Server: x\r\n", u));
  if (!bad) puts("ok   start settings (answer and redirects)");
  return bad;
}
