// SPDX-License-Identifier: GPL-3.0-or-later
/* sources: src/ps5/signin_parse.c */
#include <stdio.h>
#include <string.h>
#include "signin_parse.h"
static int bad;
#define CHECK(x) do { if (!(x)) { printf("FAIL sign-in parts: line %d, %s\n", __LINE__, #x); bad = 1; } } while (0)
#define J(s) s, strlen(s)
int main(void) {
  uint8_t h[32], back[200];
  char t[200], o[200];
  /* RFC 7636, appendix B */
  sha256("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", 43, h);
  base64url(h, 32, t);
  CHECK(!strcmp(t, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM"));
  static const struct { size_t n; const char* first; } sizes[] = {{0, "47DEQpj8HBSa-_TImW-5JCeuQeRkm5NMpJWZG3hSuFU"}, {55, 0}, {56, 0}, {63, 0}, {64, 0}, {119, 0}, {120, 0}};
  sha256("", sizes[0].n, h); base64url(h, 32, t); CHECK(!strcmp(t, sizes[0].first));
  for (size_t n = 0; n < 100; ++n) { uint8_t in[100]; for (size_t i = 0; i < n; ++i) in[i] = (uint8_t)(i * 37 + n); base64url(in, n, t); CHECK(base64url_read(t, strlen(t), back, sizeof back) == (long)n && !memcmp(in, back, n)); }
  CHECK(base64url_read("ab!d", 4, back, 10) == -1 && base64url_read("AAAA", 4, back, 2) == -1);
  CHECK(address_value("https://a/b?code=x%2By+z&state=1&intent=s", "code", o, sizeof o) == 5 && !strcmp(o, "x+y z"));
  CHECK(address_value("http://localhost/#code=1&id_token=a.b.c&state=q", "id_token", o, sizeof o) == 5 && !strcmp(o, "a.b.c"));
  CHECK(address_value("http://localhost/#state=q", "stat", o, sizeof o) == -1 && address_value("http://x/", "state", o, sizeof o) == -1);
  CHECK(address_value("http://x/?state=a&state=b", "state", o, sizeof o) == -1); /* which one? */
  CHECK(address_value("http://x/?state=%0", "state", o, sizeof o) == -1 && address_value("http://x/?state=a%00b", "state", o, sizeof o) == -1);
  CHECK(address_value("http://x/?state=12345", "state", o, 5) == -1 && address_value("http://x/?state=1234", "state", o, 5) == 4);
  CHECK(address_escape("a b/ü~", o, sizeof o) == 15 && !strcmp(o, "a%20b%2F%C3%BC~"));
  CHECK(address_escape("abc", o, 3) == -1 && address_escape("abc", o, 4) == 3);
  const char* j = " { \"n\" : null, \"deep\":{\"id\":\"wrong\",\"l\":[1,{\"id\":\"wrong\"}]}, \"id\" : \"a\\\"\\u00e9\\ud83d\\ude00\\n\" , \"x\":-1.5e3,\"t\":true }";
  CHECK(json_text(J(j), "id", o, sizeof o) == 9 && !strcmp(o, "a\"\xc3\xa9\xf0\x9f\x98\x80 "));
  CHECK(json_text(J(j), "n", o, sizeof o) == -1 && json_text(J(j), "x", o, sizeof o) == -1 && json_text(J(j), "none", o, sizeof o) == -1);
  CHECK(json_text(J(j), "id", o, 9) == -1 && json_text(J("{}"), "id", o, 9) == -1 && json_text(J("{\"id\":\"\"}"), "id", o, 9) == 0);
  for (size_t n = 0; n < strlen(j) - 1; ++n) CHECK(json_text(j, n, "id", o, sizeof o) == -1); /* cut off anywhere */
  CHECK(json_text(J("<html>"), "id", o, 9) == -1 && json_text(J("{\"id\":\"\\ud800x\"}"), "id", o, 9) == -1);
  const char* l = "[ {\"accountId\":\"1\",\"displayName\":null,\"membership\":[\"a]\",\"b\"]} , {\"accountId\":\"2\",\"displayName\":\"B c\"} ]";
  size_t at = 0, len = 0;
  const char* e = json_element(J(l), &at, &len);
  CHECK(e && json_text(e, len, "accountId", o, sizeof o) == 1 && *o == '1' && json_text(e, len, "displayName", o, sizeof o) == -1);
  e = json_element(J(l), &at, &len);
  CHECK(e && json_text(e, len, "displayName", o, sizeof o) == 3 && !strcmp(o, "B c"));
  CHECK(!json_element(J(l), &at, &len));
  at = 0; CHECK(!json_element(J("[]"), &at, &len));
  at = 0; CHECK(!json_element(J("{\"status\":401}"), &at, &len));
  base64url((const uint8_t*)"{\"nonce\":\"N1\",\"login_provider\":\"runescape\"}", 43, t);
  char token[300];
  snprintf(token, sizeof token, "head.%s.sign", t);
  CHECK(token_text(token, "nonce", o, sizeof o) == 2 && !strcmp(o, "N1") && token_text(token, "login_provider", o, sizeof o) == 9);
  CHECK(token_text("abc", "nonce", o, sizeof o) == -1 && token_text("a.!!.c", "nonce", o, sizeof o) == -1);
  if (!bad) puts("ok   sign-in parts (hash, addresses, JSON, tokens)");
  return bad;
}
