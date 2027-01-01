// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdint.h>
#include <string.h>
#include "https.h"

int sceNetInit(void);
int sceNetPoolCreate(const char*, int, int);
int sceNetPoolDestroy(int);
int sceSslInit(size_t);
int sceSslTerm(int);
int sceHttp2Init(int, int, size_t, int);
int sceHttp2Term(int);
int sceHttp2CreateTemplate(int, const char*, int, int);
int sceHttp2DeleteTemplate(int);
int sceHttp2CreateRequestWithURL(int, const char*, const char*, uint64_t);
int sceHttp2DeleteRequest(int);
int sceHttp2AddRequestHeader(int, const char*, const char*, unsigned);
int sceHttp2GetAllResponseHeaders(int, char**, size_t*);
int sceHttp2SetAutoRedirect(int, int);
int sceHttp2SetResolveTimeOut(int, unsigned);
int sceHttp2SetConnectTimeOut(int, unsigned);
int sceHttp2SetRecvTimeOut(int, unsigned);
int sceHttp2SendRequest(int, const void*, size_t);
int sceHttp2GetStatusCode(int, int*);
int sceHttp2ReadData(int, void*, size_t);

int https_ask(const char* url, const char* const* headers, const char* body, char* got, size_t room, size_t* n, const char** step) {
  int pool = -1, ssl = -1, http = -1, form = -1, request = -1, status = 0, e;
  const size_t size = body ? strlen(body) : 0;
  *n = 0;
#define DO(what, call) do { *step = what; if ((e = (call)) < 0) goto end; } while (0)
  DO("network", sceNetInit());
  DO("network memory", pool = sceNetPoolCreate("rs3n-https", 64 << 10, 0));
  DO("SSL", ssl = sceSslInit(256 << 10));
  DO("HTTP", http = sceHttp2Init(pool, ssl, 256 << 10, 1));
  DO("HTTP template", form = sceHttp2CreateTemplate(http, "Mozilla/5.0", 3, 1));
  DO("redirects", sceHttp2SetAutoRedirect(form, 0));
  DO("time limits", sceHttp2SetResolveTimeOut(form, 6000000)); /* microseconds */
  DO("time limits", sceHttp2SetConnectTimeOut(form, 6000000));
  DO("time limits", sceHttp2SetRecvTimeOut(form, 10000000));
  DO("request", request = sceHttp2CreateRequestWithURL(form, body ? "POST" : "GET", url, size));
  for (; headers && *headers; headers += 2) DO("request headers", sceHttp2AddRequestHeader(request, headers[0], headers[1], 0));
  DO("connection", sceHttp2SendRequest(request, body, size));
  DO("status", sceHttp2GetStatusCode(request, &status));
  if (status >= 300 && status < 400) {
    char* text = NULL;
    size_t length = 0;
    DO("answer headers", sceHttp2GetAllResponseHeaders(request, &text, &length));
    if (!text || length > room) { *step = "answer headers"; e = -1; goto end; }
    memcpy(got, text, length);
    *n = length;
  } else {
    while (*n < room) {
      DO("answer", sceHttp2ReadData(request, got + *n, room - *n < 65536 ? room - *n : 65536));
      if (!e) break;
      *n += (size_t)e;
    }
    if (*n == room) { *step = "answer size"; e = -1; goto end; }
  }
  e = status;
#undef DO
end:
  if (request >= 0) sceHttp2DeleteRequest(request);
  if (form >= 0) sceHttp2DeleteTemplate(form);
  if (http >= 0) sceHttp2Term(http);
  if (ssl >= 0) sceSslTerm(ssl);
  if (pool >= 0) sceNetPoolDestroy(pool);
  return e;
}
