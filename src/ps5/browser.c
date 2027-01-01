// SPDX-License-Identifier: GPL-3.0-or-later
/* The system's browser window (libSceWebBrowserDialog). Layouts as its 8.40 version checks them. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "browser.h"
#include "core_internal.h"

int sceKernelLoadStartModule(const char*, size_t, const void*, uint32_t, const void*, int*);
const char* sceKernelGetFsSandboxRandomWord(void);
int sceUserServiceInitialize(const void*);
int sceUserServiceGetInitialUser(int*);
int sceCommonDialogInitialize(void);
int sceWebBrowserDialogInitialize(void);
int sceWebBrowserDialogOpen(const void*);
int sceWebBrowserDialogUpdateStatus(void); /* 1 ready, 2 open, 3 closed */
int sceWebBrowserDialogGetResult(void*);
int sceWebBrowserDialogTerminate(void);

struct watch_for { uint64_t size; uint32_t type; const char* address; uint8_t zero[32]; };
struct question {
  uint64_t base_size; uint8_t zero[36]; uint32_t magic;
  uint64_t size; uint32_t mode, user; const char* url; const struct watch_for* until;
  uint8_t rest[0x148 - 0x50];
};
struct answer { uint64_t size; uint32_t type; char text[0x800]; uint32_t pad; char* more; uint32_t room; uint8_t zero[20]; };
struct result { int32_t how; struct answer* answer; uint8_t zero[256]; };
_Static_assert(sizeof(struct watch_for) == 0x38 && sizeof(struct question) == 0x148 && sizeof(struct answer) == 0x830, "layouts");
_Static_assert(offsetof(struct question, url) == 0x40 && offsetof(struct answer, text) == 12 && offsetof(struct answer, more) == 0x810, "layouts");

static int load(const char* name) {
  char path[128];
  const char* word = sceKernelGetFsSandboxRandomWord();
  int status = 0;
  snprintf(path, sizeof path, "/%s/common/lib/%s.sprx", word ? word : "system", name);
  int e = sceKernelLoadStartModule(path, 0, NULL, 0, NULL, &status);
  if (e < 0) core_log_sync("browser: %s not loaded (%#x)", name, (unsigned)e);
  return e;
}
int browser_ask(const char* url, const char* until, char* got, size_t room, void (*draw)(void)) {
  static int ready;
  static struct question q;
  static struct answer a;
  struct watch_for w = {.size = sizeof w, .type = 1, .address = until};
  struct result r = {.answer = &a};
  int user = -1, e, state;
  if (!ready) {
    if ((e = load("libSceCommonDialog")) < 0 || (e = load("libSceWebBrowserDialog")) < 0) return e;
    e = sceCommonDialogInitialize();
    core_log_sync("browser: dialogs %#x", (unsigned)e); /* an error here can mean: done already */
    sceUserServiceInitialize(NULL);
    ready = 1;
  }
  if ((e = sceUserServiceGetInitialUser(&user)) < 0) return e;
  if ((e = sceWebBrowserDialogInitialize()) < 0) { core_log_sync("browser: initialize %#x", (unsigned)e); return e; }
  memset(&q, 0, sizeof q);
  q.base_size = 0x30;
  q.magic = 0xC0D1A109u + (uint32_t)(uintptr_t)&q;
  q.size = sizeof q;
  q.mode = 1;
  q.user = (uint32_t)user;
  q.url = url;
  q.until = &w;
  e = sceWebBrowserDialogOpen(&q);
  if (e < 0) { core_log_sync("browser: open %#x", (unsigned)e); sceWebBrowserDialogTerminate(); return e; }
  while ((state = sceWebBrowserDialogUpdateStatus()) == 1 || state == 2) { if (draw) draw(); else usleep(16000); }
  memset(&a, 0, sizeof a);
  memset(got, 0, room);
  a.size = sizeof a;
  a.more = got;
  a.room = (uint32_t)room;
  e = sceWebBrowserDialogGetResult(&r);
  core_log_sync("browser: closed, state %d, result %#x, how %d, kind %u", state, (unsigned)e, r.how, a.type);
  sceWebBrowserDialogTerminate();
  if (e < 0) return e;
  if (!got[0]) snprintf(got, room, "%s", a.text); /* short addresses come here */
  memset(&a, 0, sizeof a);
  return got[0] != 0;
}
