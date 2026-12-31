// SPDX-License-Identifier: GPL-3.0-or-later
/* Crashes on purpose at a known place, to check the crash report. */
#include <stdlib.h>
__attribute__((noinline)) int crash_here(volatile int* p) { return *p; }
__attribute__((noinline)) int caller_of_crash(volatile int* p) { return crash_here(p) + 1; }
int main(int argc, char** argv) { free(malloc(10)); return caller_of_crash((volatile int*)(argv[argc] + 0x1234)); }
