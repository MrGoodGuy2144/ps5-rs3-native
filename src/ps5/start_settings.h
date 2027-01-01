// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef START_SETTINGS_H
#define START_SETTINGS_H
#include <stddef.h>
#include <stdint.h>
/* The client's start settings (args.txt) from Jagex's answer: names and values, a line each. They go stale within hours.
 * parse: returns the bytes put into out, 0 if the answer is not what we know. */
size_t start_settings_parse(const char* answer, size_t n, char* out, size_t room);
/* The client that belongs to them: its checksum, packed size and address. address[0] == 0: not known. */
struct client_offer { uint32_t crc; size_t size; char address[300]; };
int start_settings_offer(const char* answer, size_t n, struct client_offer* out); /* 0 if fine */
/* The next address of a redirect, only to https://<something>.runescape.com/. 0 if fine. */
int start_settings_redirect(const char* headers, size_t n, char* url, size_t room);
/* Renews the file; the old one stays if that fails. 0 if renewed. */
int start_settings_renew(const char* file, struct client_offer* offer);
#endif
