// SPDX-License-Identifier: GPL-3.0-or-later
/* Redirects the program's reads of %fs:0.
 *
 * On Linux the word at %fs:0 holds the %fs base itself, and compiled code reads
 * it to form addresses of thread variables. On the PS5 that word holds something
 * else. So in the loaded copy (never in the file) every such read gets another
 * displacement: a slot of our own, just below the program's TLS block, which
 * guest_thread_enter() fills with the thread pointer.
 *
 * The code is decoded instruction by instruction from the function starts listed
 * in .eh_frame, so bytes inside operands or data are never touched. Any %fs use
 * that is not understood stops the loader. */
#include <stdlib.h>
#include <string.h>
#include "loader.h"
#include "x86len.h"

static struct redirect { int32_t from, to; int enabled; const char* what; size_t found; } redirects[] = {
    {0, GUEST_TP_SLOT, 1, "thread pointer", 0},
    {0x28, 0, 0, "stack canary", 0}, /* left alone for now; give it a slot and enable it if needed */
};
#define NREDIR (sizeof redirects / sizeof *redirects)

typedef struct { uint64_t start, end, decoded; } func;
static int by_start(const void* a, const void* b) { const func *x = a, *y = b; return x->start < y->start ? -1 : x->start > y->start; }

/* Pointer encoding used in an FDE, from its CIE's augmentation string. */
static uint8_t fde_encoding(const uint8_t* cie, const char* name) {
  const uint8_t* p = cie + 9; /* length, id, version */
  const char* aug = (const char*)p;
  p += strlen(aug) + 1;
  while (*p++ & 0x80) {}      /* code alignment */
  while (*p++ & 0x80) {}      /* data alignment */
  if (cie[8] == 1) ++p; else while (*p++ & 0x80) {}
  if (*aug != 'z') return 0;
  while (*p++ & 0x80) {}
  for (const char* a = aug + 1; *a; ++a) {
    if (*a == 'R') return *p;
    if (*a == 'L') ++p;
    else if (*a == 'P') { if ((*p & 15) == 11 || (*p & 15) == 3) p += 5; else ldr_die("%s: unknown unwind pointer format %#x", name, *p); }
    else if (*a != 'S' && *a != 'B') break;
  }
  return 0;
}

static func* functions(const image* im, size_t* count) {
  const uint8_t* h = NULL;
  for (int i = 0; i < im->phnum; ++i) if (im->phdr[i].p_type == PT_GNU_EH_FRAME) h = im->base + im->phdr[i].p_vaddr;
  if (!h || h[0] != 1 || h[2] != 3 || h[3] != 0x3b) ldr_die("%s: no usable .eh_frame_hdr, cannot find its functions", im->name);
  uint32_t n;
  memcpy(&n, h + 8, 4);
  func* f = calloc(n + 1u, sizeof *f);
  for (uint32_t i = 0; i < n; ++i) {
    int32_t off, len, cie, range;
    memcpy(&off, h + 12 + 8 * i, 4);
    f[i].start = (uint64_t)(h + off - im->base);
    memcpy(&off, h + 16 + 8 * i, 4);
    const uint8_t* fde = h + off;
    memcpy(&len, fde, 4);
    memcpy(&cie, fde + 4, 4);
    uint8_t enc = fde_encoding(fde + 4 - cie, im->name);
    if (enc != 0x1b && enc != 0x3b) ldr_die("%s: unwind entry %u has pointer format %#x", im->name, i, enc);
    memcpy(&range, fde + 12, 4);
    f[i].end = f[i].start + (uint32_t)range;
    if (len < 12 || f[i].end > im->span) ldr_die("%s: bad unwind entry %u", im->name, i);
  }
  qsort(f, n, sizeof *f, by_start);
  *count = n;
  return f;
}

/* Instructions that may read the slot instead of %fs:0. All of them only read. */
static int known_read(const x86_insn* x) {
  if (x->vex || !x->rexw) return 0; /* 0x66 prefixes in front of REX.W are only padding */
  uint8_t reg = x->modrm >> 3 & 7;
  if (x->map == 0) switch (x->op) {
    case 0x8b:                                                     /* mov  r, m */
    case 0x03: case 0x0b: case 0x13: case 0x1b: case 0x23: case 0x2b: case 0x33: /* op r, m */
    case 0x39: case 0x3b: case 0x85: return 1;                     /* cmp, test */
    case 0x81: case 0x83: return reg == 7;                         /* cmp m, imm */
  }
  return x->map == 1 && x->op == 0xaf;                             /* imul r, m */
}

static size_t check(const image* im, uint64_t at, const x86_insn* x) {
  if (!x->fs) return 0;
  if (x->moffs || x->riprel) ldr_die("%s+%#lx: %%fs access in an unknown form", im->name, (unsigned long)at);
  if (!x->absolute) return 0; /* register or index based: relative to the real %fs base, or no memory operand */
  for (size_t k = 0; k < NREDIR; ++k) if (x->disp == redirects[k].from) {
    ++redirects[k].found;
    if (!redirects[k].enabled) return 0;
    if (!known_read(x)) ldr_die("%s+%#lx: %%fs:%#x (%s) is used by an unknown instruction (opcode %#x in map %u)",
                                im->name, (unsigned long)at, (unsigned)x->disp, redirects[k].what, x->op, x->map);
    memcpy(im->base + at + x->disp_off, &redirects[k].to, 4);
    return 1;
  }
  if (x->disp >= 0 || x->disp < -(int32_t)GUEST_TLS_SIZE)
    ldr_die("%s+%#lx: %%fs:%#x is outside the program's thread block", im->name, (unsigned long)at, (unsigned)x->disp);
  return 0;
}

void image_redirect_fs(image* im) {
  size_t n, patched = 0, partly = 0, outside = 0;
  func* f = functions(im, &n);
  for (size_t k = 0; k < NREDIR; ++k) redirects[k].found = 0;
  uint64_t done = 0;
  for (size_t i = 0; i < n; ++i) {
    uint64_t at = f[i].start < done ? done : f[i].start; /* overlapping entries: once is enough */
    int exec = 0;
    for (int k = 0; k < im->phnum; ++k)
      if (im->phdr[k].p_type == PT_LOAD && (im->phdr[k].p_flags & PF_X) && f[i].start >= im->phdr[k].p_vaddr && f[i].end <= im->phdr[k].p_vaddr + im->phdr[k].p_filesz) exec = 1;
    if (!exec) ldr_die("%s: function at %#lx is not in an executable segment", im->name, (unsigned long)f[i].start);
    x86_insn x;
    while (at < f[i].end && x86_decode(im->base + at, f[i].end - at, &x)) { patched += check(im, at, &x); at += x.len; }
    f[i].decoded = at;
    if (at < f[i].end) ++partly;
    if (at > done) done = at;
  }
  /* What was not decoded (bytes between functions, data tables, unwindless code)
   * must not contain anything that looks like a redirected access. */
  size_t k = 0;
  for (int s = 0; s < im->phnum; ++s) if (im->phdr[s].p_type == PT_LOAD && (im->phdr[s].p_flags & PF_X)) {
    uint64_t end = im->phdr[s].p_vaddr + im->phdr[s].p_filesz;
    for (uint64_t at = im->phdr[s].p_vaddr; at + 9 <= end; ++at) {
      while (k < n && f[k].decoded <= at) ++k;
      if (k < n && at >= f[k].start) { at = f[k].decoded - 1; continue; }
      x86_insn x;
      if (im->base[at] != 0x64 || !x86_decode(im->base + at, end - at, &x) || !x.fs || !x.absolute) continue;
      for (size_t r = 0; r < NREDIR; ++r) if (x.disp == redirects[r].from) {
        if (redirects[r].enabled) ldr_die("%s+%#lx: looks like %%fs:%#x outside any known function", im->name, (unsigned long)at, (unsigned)x.disp);
        ++outside;
      }
    }
  }
  free(f);
  ldr_log("%s: %zu functions decoded (%zu only partly), %zu reads of %%fs:0 redirected to %%fs:-%#x, %zu canary reads left alone%s",
          im->name, n, partly, patched, -GUEST_TP_SLOT, redirects[1].found, outside ? " (some outside functions)" : "");
}
