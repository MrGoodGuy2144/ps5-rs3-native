// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BROWSER_H
#define BROWSER_H
#include <stddef.h>
/* The console's browser in a window over the app. It closes by itself when the page goes to an address that begins with
 * `until`; that address is then put into `got`. 1: that happened, 0: closed by the user, below 0: a system error. */
int browser_ask(const char* url, const char* until, char* got, size_t room, void (*draw)(void));
void browser_test(void); /* RS3N_BROWSER=1 */
#endif
