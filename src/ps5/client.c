// SPDX-License-Identifier: GPL-3.0-or-later
/* Updates of Jagex's client, straight from Jagex. In client/:
 *   rs2client       the one that is started         rs2client.old   the one before it
 *   trial           checksum and starts of a new version that has not shown the game yet
 *   skip            checksum of a version that is not wanted, and by which build of this app ("once": only the next start) */
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "client.h"
#include "core.h"
#include "core_internal.h"
#include "https.h"
#include "loader.h"
#include "lzma.h"
#include "screen.h"
#include "sdl_console.h"

#define DIR GUEST_DIR "/client/"
#define NOW DIR "rs2client"
#define OLD DIR "rs2client.old"
#define NEW DIR "rs2client.new"
#define TRIAL DIR "trial"
#define SKIP DIR "skip"
#define MAX_CLIENT ((size_t)256 << 20)
static const char g_build[] = __DATE__ "-" __TIME__;

enum { DOWNLOADING, UNPACKING, SAVING, DONE, FAILED };
static struct { const struct client_offer* offer; size_t got, unpacked, size; int at; char why[120]; } g;

static int exists(const char* path) { struct stat st; return !stat(path, &st); }
static int file_crc(const char* path, uint32_t* crc) {
  static uint8_t part[1 << 20];
  int fd = open(path, O_RDONLY);
  ssize_t n;
  if (fd < 0) return -1;
  for (*crc = 0; (n = read(fd, part, sizeof part)) > 0;) *crc = crc32_more(*crc, part, (size_t)n);
  close(fd);
  return n < 0 ? -1 : 0;
}
static int write_all(const char* path, const void* p, size_t n, mode_t mode) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
  if (fd < 0) return -1;
  for (const char* at = p; n;) {
    ssize_t w = write(fd, at, n < 1 << 20 ? n : 1 << 20);
    if (w <= 0) { int e = errno; close(fd); errno = e; return -1; }
    at += w;
    n -= (size_t)w;
  }
  int bad = fsync(fd);
  return close(fd) || bad ? -1 : 0;
}
/* "checksum word" */
static int note_read(const char* path, uint32_t* crc, char word[40]) {
  FILE* f = fopen(path, "r");
  int n = f ? fscanf(f, "%u %39[^\n]", crc, word) : 0;
  if (f) fclose(f);
  return n == 2;
}
static void note_write(const char* path, uint32_t crc, const char* word) {
  char t[80];
  int n = snprintf(t, sizeof t, "%u %s\n", crc, word);
  if (write_all(path, t, (size_t)n, 0644)) core_log_sync("client: %s cannot be written (error %d)", path, errno);
}

static int failed(const char* why, int code) {
  snprintf(g.why, sizeof g.why, "%s (%d, %#x).", why, code, (unsigned)code);
  core_log_sync("client: %s", g.why);
  return -1;
}
/* Is it a program that this app can load? Its imports are only reported: many are never called. */
static int check(const uint8_t* p, size_t n) {
  const Elf64_Ehdr* h = (const void*)p;
  int dynamic = 0;
  if (n < sizeof *h || memcmp(h->e_ident, ELFMAG, SELFMAG) || h->e_ident[EI_CLASS] != ELFCLASS64 || h->e_machine != EM_X86_64 || h->e_type != ET_DYN ||
      h->e_phentsize != sizeof(Elf64_Phdr) || h->e_phoff > n || (n - h->e_phoff) / sizeof(Elf64_Phdr) < h->e_phnum || h->e_phoff % 8) return failed("The new version is no Linux program", 0);
  const Elf64_Phdr* ph = (const void*)(p + h->e_phoff);
  for (int i = 0; i < h->e_phnum; ++i) {
    if (ph[i].p_type == PT_DYNAMIC) dynamic = 1;
    if (ph[i].p_offset > n || ph[i].p_filesz > n - ph[i].p_offset) return failed("The new version is not complete", i);
    if (ph[i].p_type == PT_TLS && (ph[i].p_filesz || ph[i].p_memsz > GUEST_TLS_SIZE)) return failed("The new version needs a newer version of this app", (int)ph[i].p_memsz);
  }
  return dynamic ? 0 : failed("The new version is no Linux program", 1);
}
static int install(void) {
  const struct client_offer* o = g.offer;
  const char* step = "";
  uint32_t crc;
  /* A page of room shows when more comes than announced. */
  uint8_t* packed = core_direct_alloc((o->size + 0x4000 + 0xffff) & ~(size_t)0xffff, "client download");
  if (!packed) return failed("There is not enough memory", 0);
  int status = https_ask(o->address, NULL, NULL, (char*)packed, o->size + 0x4000, &g.got, &step);
  if (status != 200) { core_log_sync("client: download stopped at %s", step); return failed("The download did not work", status); }
  if (g.got != o->size) return failed("The download has the wrong size", (int)g.got);
  size_t size = lzma_size(packed, g.got);
  if (!size || size > MAX_CLIENT) return failed("The download cannot be unpacked", 1);
  uint8_t* out = core_direct_alloc((size + 0xffff) & ~(size_t)0xffff, "client");
  if (!out) return failed("There is not enough memory", 1);
  g.size = size;
  __atomic_store_n(&g.at, UNPACKING, __ATOMIC_RELEASE);
  if (lzma_unpack(packed, g.got, out, size, &g.unpacked)) return failed("The download cannot be unpacked", 2);
  if (crc32_more(0, out, size) != o->crc) return failed("The download is damaged", 0);
  if (check(out, size)) return -1;
  __atomic_store_n(&g.at, SAVING, __ATOMIC_RELEASE);
  mkdir(GUEST_DIR "/client", 0777);
  if (write_all(NEW, out, size, 0755) || file_crc(NEW, &crc)) { int e = errno; unlink(NEW); return failed("The new version cannot be saved", e); }
  if (crc != o->crc) { unlink(NEW); return failed("The new version was not saved correctly", 0); }
  note_write(TRIAL, crc, "0");
  if (exists(NOW) && rename(NOW, OLD)) return failed("The old version cannot be moved", errno);
  if (rename(NEW, NOW)) { int e = errno; rename(OLD, NOW); return failed("The new version cannot be moved", e); }
  core_log_sync("client: updated to %u, %zu bytes", crc, size);
  return 0;
}
static void* work(void* unused) {
  (void)unused;
  int bad = install();
  __atomic_store_n(&g.at, bad ? FAILED : DONE, __ATOMIC_RELEASE);
  return NULL;
}
static int install_with_picture(const struct client_offer* offer) {
  char line[80];
  struct page p = {.title = "RuneScape update", .footer = "This takes less than a minute.", .line = {"Jagex has a new version of RuneScape.", "", line}, .lines = 3, .choice = -1};
  pthread_t t;
  pthread_attr_t a;
  int shown = -1;
  memset(&g, 0, sizeof g);
  g.offer = offer;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 1 << 20);
  int e = pthread_create(&t, &a, work, NULL);
  pthread_attr_destroy(&a);
  if (e) return failed("The download cannot be started", e);
  for (;;) {
    int at = __atomic_load_n(&g.at, __ATOMIC_ACQUIRE);
    if (at >= DONE) break;
    int percent = at == DOWNLOADING ? (int)(__atomic_load_n(&g.got, __ATOMIC_RELAXED) * 100 / offer->size)
                : at == UNPACKING ? (int)(__atomic_load_n(&g.unpacked, __ATOMIC_RELAXED) * 100 / g.size) : 0;
    if (at * 1000 + percent != shown) {
      shown = at * 1000 + percent;
      if (at == SAVING) snprintf(line, sizeof line, "Saving...");
      else snprintf(line, sizeof line, "%s... %d %%", at == DOWNLOADING ? "Downloading" : "Unpacking", percent);
      screen_page(&p);
    }
    screen_draw();
  }
  pthread_join(t, NULL);
  return g.at == DONE ? 0 : -1;
}
static int ask(const char* title, const char* text, const char* const* answers, int n) {
  core_log_sync("client: asking: %s", text);
  struct page p = {.title = title, .footer = text, .lines = n, .choice = 0};
  for (int i = 0; i < n; ++i) p.line[i] = answers[i];
  return screen_ask(&p) == PAD_CROSS ? p.choice : n - 1; /* the last one: quit */
}

int client_update(const struct client_offer* offer) {
  uint32_t have = 0, crc = 0;
  char word[40];
  unlink(NEW);
  if (!exists(NOW) && exists(OLD)) rename(OLD, NOW); /* stopped between the two renames */
  int there = !file_crc(NOW, &have);
  if (!offer->address[0]) {
    if (there) goto trial;
    core_notify("RuneScape itself is not here yet, and Jagex cannot be reached to download it.");
    sleep(5);
    return CLIENT_LEAVE;
  }
  if (there && have == offer->crc) { core_log_sync("client: up to date (%u)", have); unlink(SKIP); goto trial; }
  if (there && note_read(SKIP, &crc, word) && crc == offer->crc) {
    if (!strcmp(word, "once")) { unlink(SKIP); core_log_sync("client: not updated this time"); return CLIENT_GO; }
    if (!strcmp(word, g_build)) { core_log_sync("client: version %u is not wanted", crc); return CLIENT_GO; }
  }
  core_log_sync("client: have %u, Jagex has %u (%zu bytes to download)", have, offer->crc, offer->size);
  if (screen_open()) {
    if (there) return CLIENT_GO;
    core_notify("RuneScape needs to be downloaded, but the screen cannot be opened.");
    return CLIENT_LEAVE;
  }
  while (install_with_picture(offer)) {
    static const char* const with[] = {"Try again", "Play the version that is here", "Quit"}, *const without[] = {"Try again", "Quit"};
    int a = ask("The update did not work", g.why, there ? with : without, there ? 3 : 2);
    if (a == 0) continue;
    if (a == 2 || !there) return CLIENT_LEAVE;
    note_write(SKIP, offer->crc, "once");
    return CLIENT_RESTART;
  }
  struct page p = {.title = "RuneScape update", .footer = "", .line = {"Updated. The game starts now..."}, .lines = 1, .choice = -1};
  screen_page(&p);
  for (int i = 0; i < 60; ++i) screen_draw();
  return CLIENT_RESTART;

trial:
  if (!note_read(TRIAL, &crc, word)) return CLIENT_GO;
  if (crc != have) { unlink(TRIAL); return CLIENT_GO; }
  if (!strcmp(word, "0") || !exists(OLD) || screen_open()) { note_write(TRIAL, have, "1"); return CLIENT_GO; }
  static const char* const answers[] = {"Try the new version again", "Go back to the version before", "Quit"};
  int a = ask("RuneScape was updated", "Last time the new version did not get as far as the game.", answers, 3);
  if (a == 2) return CLIENT_LEAVE;
  if (a == 0) { note_write(TRIAL, have, "0"); return CLIENT_RESTART; }
  if (rename(OLD, NOW)) core_log_sync("client: cannot go back (error %d)", errno);
  else { unlink(TRIAL); note_write(SKIP, have, g_build); core_log_sync("client: back to the version before"); }
  return CLIENT_RESTART;
}

static void* watch(void* unused) {
  (void)unused;
  while (__atomic_load_n(&core_frames, __ATOMIC_RELAXED) < 900) sleep(1);
  unlink(TRIAL);
  core_log_sync("client: the new version works");
  return NULL;
}
void client_watch(void) {
  pthread_t t;
  pthread_attr_t a;
  if (!exists(TRIAL)) return;
  pthread_attr_init(&a);
  pthread_attr_setstacksize(&a, 256 << 10);
  pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
  if (pthread_create(&t, &a, watch, NULL)) core_log("client: no thread to watch the new version");
  pthread_attr_destroy(&a);
}
