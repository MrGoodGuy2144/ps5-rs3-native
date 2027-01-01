// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SIGNIN_H
#define SIGNIN_H
enum { SIGNIN_GO, SIGNIN_RESTART, SIGNIN_LEAVE };
/* Makes sure there is a game session before the client starts. set: gets the client's three JX_ settings.
 * GO: start the client. RESTART: signed in, but this app has used the screen: start it anew. LEAVE: the user gave up.
 * had: 1 if env.txt has a session of its own, which is then used until somebody signs in here. */
int signin(int had, void (*set)(const char* line));
#endif
