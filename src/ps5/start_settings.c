// SPDX-License-Identifier: GPL-3.0-or-later
/* Gets the start settings with the console's own HTTPS library, which checks the server's certificate. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "start_settings.h"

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
int sceHttp2GetAllResponseHeaders(int, char**, size_t*);
int sceHttp2SetAutoRedirect(int, int);
int sceHttp2SetResolveTimeOut(int, unsigned);
int sceHttp2SetConnectTimeOut(int, unsigned);
int sceHttp2SetRecvTimeOut(int, unsigned);
int sceHttp2SendRequest(int, const void*, size_t);
int sceHttp2GetStatusCode(int, int*);
int sceHttp2ReadData(int, void*, size_t);

static char g_answer[256 << 10], g_lines[256 << 10];

/* Returns the size of the answer, or -1 with the step that failed. */
static int get(const char** step, int* code) {
  char url[2048] = "https://rs.config.runescape.com/l=0/jav_config.ws?binaryType=4"; /* 4: Linux */
  int pool = -1, ssl = -1, http = -1, form = -1, size = -1;
#define DO(what, call) do { *step = what; *code = (call); if (*code < 0) goto end; } while (0)
  DO("network", sceNetInit());
  DO("network memory", pool = sceNetPoolCreate("rs3n-settings", 64 << 10, 0));
  DO("SSL", ssl = sceSslInit(256 << 10));
  DO("HTTP", http = sceHttp2Init(pool, ssl, 256 << 10, 1));
  DO("HTTP template", form = sceHttp2CreateTemplate(http, "Mozilla/5.0", 3, 1));
  DO("redirects", sceHttp2SetAutoRedirect(form, 0)); /* they are checked below */
  DO("time limits", sceHttp2SetResolveTimeOut(form, 6000000));
  DO("time limits", sceHttp2SetConnectTimeOut(form, 6000000));
  DO("time limits", sceHttp2SetRecvTimeOut(form, 6000000));
  for (int hop = 0; hop < 5 && size < 0; ++hop) {
    int status = 0, request, n = 0, got = 0;
    char* headers = NULL;
    size_t length = 0;
    DO("request", request = sceHttp2CreateRequestWithURL(form, "GET", url, 0));
    *step = "connection";
    if ((*code = sceHttp2SendRequest(request, NULL, 0)) >= 0 && (*code = sceHttp2GetStatusCode(request, &status)) >= 0) {
      if (status == 200) {
        *step = "answer";
        while (n < (int)sizeof g_answer && (got = sceHttp2ReadData(request, g_answer + n, sizeof g_answer - (size_t)n)) > 0) n += got;
        *code = got;
        if (!got) size = n;
      } else {
        *step = "redirect";
        *code = status;
        if (status < 300 || status > 399 || sceHttp2GetAllResponseHeaders(request, &headers, &length) < 0 || !headers || length > 65536 ||
            start_settings_redirect(headers, length, url, sizeof url)) hop = 5;
      }
    } else hop = 5;
    sceHttp2DeleteRequest(request);
  }
#undef DO
end:
  if (form >= 0) sceHttp2DeleteTemplate(form);
  if (http >= 0) sceHttp2Term(http);
  if (ssl >= 0) sceSslTerm(ssl);
  if (pool >= 0) sceNetPoolDestroy(pool);
  return size;
}

int start_settings_renew(const char* file) {
  const char* step = "";
  char next[300];
  int code = 0, n = get(&step, &code);
  if (n < 0) n = get(&step, &code); /* once more: the network may just be waking up */
  if (n < 0) { core_log_sync("start settings: not renewed, %s failed (%#x)", step, (unsigned)code); return -1; }
  size_t size = start_settings_parse(g_answer, (size_t)n, g_lines, sizeof g_lines);
  if (!size) { core_log_sync("start settings: not renewed, unexpected answer from Jagex (%d bytes)", n); return -1; }
  snprintf(next, sizeof next, "%s.new", file);
  int fd = open(next, O_WRONLY | O_CREAT | O_TRUNC, 0644), bad = fd < 0 || write(fd, g_lines, size) != (ssize_t)size;
  if (fd >= 0 && close(fd)) bad = 1;
  if (bad || rename(next, file)) { core_log_sync("start settings: cannot be written (error %d)", errno); return -1; }
  core_log_sync("start settings: renewed, %zu bytes", size);
  return 0;
}
