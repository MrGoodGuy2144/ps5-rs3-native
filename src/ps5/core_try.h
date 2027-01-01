// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
int core_try(void (*fn)(void*), void* arg); /* 1: it came to its end, 0: it crashed. It must not hold locks or memory. */
void core_try_catch(void);                  /* first thing in the crash handler: does not return if core_try() is at work in this thread */
