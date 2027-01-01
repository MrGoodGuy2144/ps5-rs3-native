// SPDX-License-Identifier: GPL-3.0-or-later
/* Gets the start settings from Jagex; see https.h. */
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "https.h"
#include "start_settings.h"

static char g_answer[256 << 10], g_lines[256 << 10];

/* Returns the size of the answer, or -1 with the step that failed. */
static int get(const char** step, int* code) {
  char url[2048] = "https://rs.config.runescape.com/l=0/jav_config.ws?binaryType=4"; /* 4: Linux */
  for (int hop = 0; hop < 5; ++hop) {
    size_t n;
    *code = https_ask(url, NULL, NULL, g_answer, sizeof g_answer, &n, step);
    if (*code == 200) return (int)n;
    if (*code >= 0) *step = "redirect";
    if (*code < 300 || *code > 399 || start_settings_redirect(g_answer, n, url, sizeof url)) return -1;
  }
  return -1;
}

int start_settings_renew(const char* file, struct client_offer* offer) {
  memset(offer, 0, sizeof *offer);
  const char* step = "";
  char next[300];
  int code = 0, n = get(&step, &code);
  if (n < 0) n = get(&step, &code); /* once more: the network may just be waking up */
  if (n < 0) { core_log_sync("start settings: not renewed, %s failed (%#x)", step, (unsigned)code); return -1; }
  size_t size = start_settings_parse(g_answer, (size_t)n, g_lines, sizeof g_lines);
  if (!size) { core_log_sync("start settings: not renewed, unexpected answer from Jagex (%d bytes)", n); return -1; }
  if (start_settings_offer(g_answer, (size_t)n, offer)) core_log_sync("start settings: they do not say which client belongs to them");
  snprintf(next, sizeof next, "%s.new", file);
  int fd = open(next, O_WRONLY | O_CREAT | O_TRUNC, 0644), bad = fd < 0 || write(fd, g_lines, size) != (ssize_t)size;
  if (fd >= 0 && close(fd)) bad = 1;
  if (bad || rename(next, file)) { core_log_sync("start settings: cannot be written (error %d)", errno); return -1; }
  core_log_sync("start settings: renewed, %zu bytes", size);
  return 0;
}
