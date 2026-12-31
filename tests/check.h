/* PASS/FAIL lines for the test programs. The output is the same on every run, so it can be compared. */
#pragma once
#include <stdio.h>
static int checks_failed;
static void check_(const char* what, int ok, const char* file, int line) {
  if (ok) printf("PASS %s\n", what); else { printf("FAIL %s (%s:%d)\n", what, file, line); ++checks_failed; }
  fflush(stdout);
}
#define CHECK(what, ok) check_(what, !!(ok), __FILE__, __LINE__)
#define CHECK_END() (printf("%s\n", checks_failed ? "SOME CHECKS FAILED" : "all passed"), fflush(stdout), checks_failed ? 1 : 0)
