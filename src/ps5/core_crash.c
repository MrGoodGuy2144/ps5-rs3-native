// SPDX-License-Identifier: GPL-3.0-or-later
/* Crash report: registers, where the code was, likely callers, last import calls. */
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <unistd.h>
#include "core_internal.h"
#include "core_try.h"
#include "crash_regs.h"
#include "loader.h"
#include "trace.h"

static const int g_signals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGSYS};

/* Reported as well, but the program may take them over. Without a handler the app would vanish without a word. */
static const int g_more_signals[] = {SIGABRT, SIGTRAP, SIGSYS};

int core_owns_signal(int n) {
  for (size_t i = 0; i < sizeof g_signals / sizeof *g_signals; ++i) if (g_signals[i] == n) return 1;
  return 0;
}

/* Reads one word; 0 if nothing is mapped there (the kernel checks it for us). */
int core_read_word(uint64_t at, uint64_t* out) {
  static int ends[2] = {-1, -1};
  if (ends[0] < 0 && pipe(ends)) { ends[0] = -1; return 0; }
  return write(ends[1], (const void*)at, 8) == 8 && read(ends[0], out, 8) == 8;
}

static const char* where(uint64_t a, unsigned long* off) {
  const image* im = image_from_addr((void*)a);
  *off = im ? (unsigned long)(a - (uint64_t)im->base) : (unsigned long)a;
  return im ? im->name : "outside the program";
}

static void show_ring(const struct guest_thread* t) {
  core_log("last import calls of thread %d, newest first:", t->number);
  for (uint32_t k = 1; k <= CALL_RING && k <= t->ring_at; ++k) {
    uint32_t at = (t->ring_at - k) & (CALL_RING - 1), i = t->ring[at].import;
    unsigned long off;
    const char* im = where((uint64_t)t->ring[at].caller, &off);
    core_log("  %2u %s from %s+%#lx", k, i < g_nslots ? g_slots[i].name : "?", im, off);
  }
}

static void on_crash(int sig, siginfo_t* si, void* ucv) {
  core_try_catch();
  static volatile int busy;
  static pthread_t reporter;
  slx_crash_regs r;
  unsigned long off;
  int known = guest_thread_entered();
  if (__atomic_exchange_n(&busy, 1, __ATOMIC_SEQ_CST)) {
    if (reporter && pthread_equal(reporter, pthread_self())) { /* the report itself crashed */
      core_program_ended(ENDED_CRASHED, 128 + sig);
    }
    for (;;) sleep(1000); /* many threads may run into the same thing: the first one reports */
  }
  reporter = pthread_self();
  slx_decode_ps5_ucontext(ucv, &r);
  const char* im = where(r.rip, &off);
  core_log_sync("CRASH signal %d at address %p, in %s+%#lx, trap %u error %#lx, thread %d", sig, si ? si->si_addr : NULL, im, off,
                r.trapno, (unsigned long)r.err, known ? guest_self()->number : 0);
#define L(x) (unsigned long)r.x
  core_log("rax %016lx rbx %016lx rcx %016lx rdx %016lx", L(rax), L(rbx), L(rcx), L(rdx));
  core_log("rsi %016lx rdi %016lx rbp %016lx rsp %016lx", L(rsi), L(rdi), L(rbp), L(rsp));
  core_log("r8  %016lx r9  %016lx r10 %016lx r11 %016lx rip %016lx", L(r8), L(r9), L(r10), L(r11), L(rip));
  core_log("our code: slot_hook is at %p", (void*)slot_hook_address());
  int shown = 0;
  for (uint64_t at = r.rsp & ~7ull, end = at + 8192, v; at < end && shown < 24; at += 8) {
    if (!core_read_word(at, &v)) break;
    if (!image_from_addr((void*)v)) continue;
    im = where(v, &off);
    core_log("  stack+%#lx: %s+%#lx", (unsigned long)(at - r.rsp), im, off);
    ++shown;
  }
  if (known) show_ring(guest_self());
  core_flush();
  reporter = 0;
  busy = 0;
  core_program_ended(ENDED_CRASHED, 128 + sig);
}

void core_crash_handlers(void) {
  struct sigaction a;
  memset(&a, 0, sizeof a);
  a.sa_sigaction = on_crash;
  a.sa_flags = SA_SIGINFO | SA_NODEFER | SA_ONSTACK;
  for (size_t i = 0; i < sizeof g_signals / sizeof *g_signals; ++i)
    if (sigaction(g_signals[i], &a, NULL)) core_log("no crash handler for signal %d (error %d)", g_signals[i], errno);
  for (size_t i = 0; i < sizeof g_more_signals / sizeof *g_more_signals; ++i) sigaction(g_more_signals[i], &a, NULL);
}
