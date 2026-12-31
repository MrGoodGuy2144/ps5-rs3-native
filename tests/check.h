/* PASS/FAIL lines for the test programs. The output is the same on every run, so it can be compared. */
#pragma once
#include <stdio.h>
static int checks_failed;
static void check_(const char* what, int ok, const char* file, int line) {
#ifdef CHECK_QUIET
  if (ok) return;
#endif
  if (ok) printf("PASS %s\n", what); else { printf("FAIL %s (%s:%d)\n", what, file, line); ++checks_failed; }
  fflush(stdout);
}
#define CHECK(what, ok) check_(what, !!(ok), __FILE__, __LINE__)
#ifndef CHECK_QUIET
#define CHECK_END() (printf("%s\n", checks_failed ? "SOME CHECKS FAILED" : "all passed"), fflush(stdout), checks_failed ? 1 : 0)
#else /* one line for tests/run.sh */
#define CHECK_END() (checks_failed ? 1 : (printf("ok   ps5 %s, console code\n", CHECK_QUIET), 0))
#endif
