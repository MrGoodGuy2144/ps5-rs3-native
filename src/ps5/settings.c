// SPDX-License-Identifier: GPL-3.0-or-later
/* See settings.h. One entry of the client's list, found by its shape, so that a new build of the client does not matter:
 *   +0 its functions, +8 the client's database object (the same in all of them, right behind the list), +16 its name,
 *   +24 value, +28 smallest, +32 largest, +36 "MaxLower" (all int). */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "core_try.h"
#include "settings.h"

#define NEAR 0x4000
#define LAYOUT 10 /* the "Version" the client writes with them; without it, it takes them for older ones and converts them */

static int good_name(const uint8_t* p, const uint8_t* end) {
  int n = 0;
  if (*p < 'A' || *p > 'Z') return 0;
  for (; p + n < end && p[n]; ++n) if (n > 36 || !((p[n] | 32) >= 'a' && (p[n] | 32) <= 'z')) return 0;
  return n >= 3 && p + n < end;
}
int settings_find(const uint8_t* memory, size_t size, const uint8_t* from, const uint8_t* anchor, const uint8_t* text, const uint8_t* text_end,
                  const uint8_t* image, const uint8_t* image_end, struct settings_list* out) {
  const uint8_t *end = memory + (size & ~(size_t)7), *p = from && from >= memory && from < end ? from + 8 : memory;
  for (; p + 8 <= end; p += 8) {
    if (*(const uint8_t* const*)p != anchor || p - memory < 16 || end - p < 24) continue;
    const uint8_t *owner = *(const uint8_t* const*)(p - 8), *low = p - memory > NEAR ? p - NEAR : memory, *high = end - p > NEAR ? p + NEAR : end;
    if (owner <= p || owner > p + NEAR) continue;
    if (owner < high) high = owner;
    out->n = 0;
    out->at = p;
    for (const uint8_t* q = low + 16; q + 24 <= high && out->n < SETTINGS_MOST; q += 8) {
      const uint8_t *name = *(const uint8_t* const*)q, *table = *(const uint8_t* const*)(q - 16);
      int v[4];
      if (*(const uint8_t* const*)(q - 8) != owner || name < text || name >= text_end || table < image || table >= image_end || !good_name(name, text_end)) continue;
      if (!strcmp((const char*)name, "DeviceCapOverrides") || !strcmp((const char*)name, "Language")) continue; /* of the device, not chosen; the first holds bytes */
      memcpy(v, q + 8, sizeof v);
      if (v[1] < 0 || v[2] > 100000 || v[0] < v[1] || v[0] > v[2] || v[3] < v[1] || v[3] > v[2]) continue;
      out->s[out->n++] = (struct setting){(const char*)name, v[0], v[3]};
    }
    if (out->n >= 20) return 1;
  }
  return 0;
}

int settings_write(const char* path, const struct settings_list* l) {
  static char b[SETTINGS_MOST * 128];
  char next[300];
  int n = snprintf(b, sizeof b, "Version %d\n", LAYOUT);
  for (int i = 0; i < l->n; ++i) n += snprintf(b + n, sizeof b - (size_t)n, "%s %d\n%s_MaxLower %d\n", l->s[i].name, l->s[i].value, l->s[i].name, l->s[i].lower);
  snprintf(next, sizeof next, "%s.new", path);
  int fd = open(next, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return -1;
  int bad = write(fd, b, (size_t)n) != n || fsync(fd);
  if (close(fd)) bad = 1;
  if (bad || rename(next, path)) { int e = errno; unlink(next); errno = e; return -1; }
  return 0;
}
int settings_read(const char* path, char names[][48], int* values, int most) {
  char b[128];
  int n = 0;
  FILE* f = fopen(path, "r");
  if (!f) return -1;
  while (n < most && fgets(b, sizeof b, f)) if (sscanf(b, "%47[A-Za-z_] %d", names[n], &values[n]) == 2) ++n;
  fclose(f);
  return n;
}

#ifndef __linux__
#include "loader.h"
int scePthreadSetprio(pthread_t thread, int priority); /* 256 is the highest, 700 normal */
#define KEPT GUEST_DIR "/settings-kept.txt"
#define CLIENTS GUEST_DIR "/home/Jagex/RuneScape/Settings.jcache"

void settings_restore(void) {
  static char names[2 * SETTINGS_MOST + 8][48], error[200];
  static int values[2 * SETTINGS_MOST + 8];
  int n = settings_read(KEPT, names, values, 2 * SETTINGS_MOST + 8);
  if (n < 0) { core_log("settings: none kept yet"); return; }
  int changed = n ? settings_db_put(CLIENTS, names, values, n, error, sizeof error) : 0;
  if (changed < 0) core_log_sync("settings: could not be put back: %s", error);
  else core_log("settings: %d kept, %d of them were missing or different in the client's file", n, changed);
}

/* The part of the program that holds `p` and can be read (its code cannot). */
static int readable(const image* im, int i, const uint8_t** from, const uint8_t** to) {
  const Elf64_Phdr* h = &im->phdr[i];
  if (h->p_type != PT_LOAD || h->p_flags & (PF_X | PF_W) || !(h->p_flags & PF_R)) return 0;
  *from = im->base + h->p_vaddr;
  *to = *from + h->p_filesz;
  return 1;
}
static const uint8_t *g_text, *g_text_end, *g_anchor;
static int find_names(void) {
  static const char name[] = "\0GameRenderScale"; /* with both zeros */
  const image* im = &g_images[0];
  for (int i = 0; i < im->phnum; ++i) {
    if (!readable(im, i, &g_text, &g_text_end)) continue;
    for (const uint8_t* p = g_text; (p = memchr(p, 'G', (size_t)(g_text_end - p))); ++p)
      if (p > g_text && g_text_end - p >= (ptrdiff_t)sizeof name && !memcmp(p - 1, name, sizeof name)) { g_anchor = p; return 1; }
  }
  return 0;
}

/* settings_find(), and a place that cannot be read only ends the search there. */
struct job { const uint8_t *memory, *from; size_t size; struct settings_list* out; int found; };
static void do_job(void* p) {
  struct job* j = p;
  const image* im = &g_images[0];
  j->found = settings_find(j->memory, j->size, j->from, g_anchor, g_text, g_text_end, im->base, im->base + im->span, j->out);
}
static int try_find(const uint8_t* memory, size_t size, const uint8_t* from, struct settings_list* out) {
  static int told;
  struct job j = {memory, from, size, out, 0};
  if (core_try(do_job, &j)) return j.found;
  if (!told++) core_log("settings: a part of the memory at %p cannot be read; left out", (const void*)memory);
  return 0;
}

/* Blocks of memory may go away: each piece is read while core_direct_hold() keeps it. */
static int search(struct settings_list* l) {
  static struct settings_list more;
  const size_t piece = (size_t)1 << 20;
  int found = 0;
  const uint8_t* block;
  const char* what;
  size_t size;
  for (int b = 0; core_direct_block(b, &block, &size, &what); ++b)
    /* Only the heap: thread stacks have guard pages that cannot be read, and a program image may be in such a block. */
    for (size_t at = strcmp(what, "the program's heap") ? size : 0; at < size; at += piece) {
      size_t n = size - at < piece + 2 * NEAR ? size - at : piece + 2 * NEAR; /* pieces overlap: no list is cut in two */
      if (!core_direct_hold(block + at, n)) break;
      for (const uint8_t* from = NULL; try_find(block + at, n, from, &more); from = more.at) {
        if (found && more.at == l->at) continue;
        if (!found || more.n > l->n) *l = more;
        ++found;
      }
      core_direct_release();
      usleep(300); /* threads here run until they wait */
    }
  return found;
}
static int again(struct settings_list* l, const uint8_t* at) { /* the list at a known place; 0: it is gone */
  size_t before = NEAR, after = NEAR; /* less at the edges of a block */
  while (before > 16 && !core_direct_hold(at - before, before)) before /= 2;
  if (before > 16) core_direct_release();
  while (after > 64 && !core_direct_hold(at, after)) after /= 2;
  if (after > 64) core_direct_release();
  if (!core_direct_hold(at - before, before + after)) return 0;
  const uint8_t* from = NULL;
  int ok;
  while ((ok = try_find(at - before, before + after, from, l)) && l->at != at) from = l->at;
  core_direct_release();
  return ok;
}

static void* keeper(void* unused) {
  static struct settings_list last, now;
  (void)unused;
  scePthreadSetprio(pthread_self(), 720);
  sleep(15);
  if (!find_names()) { core_log("settings: this client has no such names; they are not kept"); return NULL; }
  for (int tries = 0;; ++tries) {
    int found = search(&last);
    if (!found) { if (tries < 3) core_log("settings: the client's list is not there yet"); sleep(tries < 12 ? 10 : 60); continue; }
    core_log("settings: %d of the client's found at %p (%d lists)", last.n, (const void*)last.at, found);
    /* The list as found is what the client read from its file, or its defaults; only a change is somebody's choice. */
    for (sleep(1); again(&now, last.at); sleep(1)) {
      int changed = now.n != last.n;
      for (int i = 0; i < now.n && i < last.n; ++i)
        if (now.s[i].value != last.s[i].value || now.s[i].lower != last.s[i].lower) {
          ++changed;
          core_log("settings: %s %d -> %d", now.s[i].name, last.s[i].value, now.s[i].value);
        }
      if (!changed) continue;
      if (now.n < last.n) { core_log("settings: %d became %d; looked for again", last.n, now.n); break; }
      last = now;
      if (settings_write(KEPT, &last)) core_log("settings: cannot be kept (error %d)", errno);
    }
    sleep(5);
  }
  return NULL;
}
void settings_start(void) {
  pthread_t t;
  int e = pthread_create(&t, NULL, keeper, NULL);
  if (e) core_log("settings: no thread (error %d)", e); else pthread_detach(t);
}
#endif
