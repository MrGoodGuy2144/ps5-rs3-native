// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef HTTPS_H
#define HTTPS_H
#include <stddef.h>
/* One request with the console's own HTTPS library, which checks the server's certificate. Redirects are not followed.
 * headers: name, value, name, value, NULL, or NULL. body: NULL for GET. got: the answer, or of a redirect its headers.
 * *n grows while the answer comes in.
 * Returns the HTTP status with *n bytes in got, or below 0 with the failing step in *step. */
int https_ask(const char* url, const char* const* headers, const char* body, char* got, size_t room, size_t* n, const char** step);
#endif
