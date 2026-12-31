/* Not from musl: declarations for the calendar functions, on the Linux struct tm. */
#pragma once
#include "../../src/ps5/linux_files.h"
#define tm linux_tm
static int __month_to_secs(int, int);
static long long __year_to_secs(long long, int *);
