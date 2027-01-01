// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef CLIENT_H
#define CLIENT_H
#include "start_settings.h"
enum { CLIENT_GO, CLIENT_RESTART, CLIENT_LEAVE };
/* Keeps Jagex's client up to date before it starts. offer: what Jagex has (address[0] == 0: not known).
 * GO: start it. RESTART: this app has used the screen: start it anew. LEAVE: the user gave up, or there is no client. */
int client_update(const struct client_offer* offer);
/* A new version counts as good once it has shown the game for a while. */
void client_watch(void);
#endif
