// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef SIGNIN_PARSE_H
#define SIGNIN_PARSE_H
#include <stddef.h>
#include <stdint.h>
/* What signing in needs to calculate and to read. Nothing here knows the console. */
void sha256(const void* data, size_t n, uint8_t out[32]);
void base64url(const uint8_t* in, size_t n, char* out);             /* out: 4 * n / 3 + 2 */
long base64url_read(const char* in, size_t n, uint8_t* out, size_t room); /* bytes, or -1 */
/* The value of `name` after the first ? or # of an address, decoded. Length, or -1 if missing, twice there or too long. */
long address_value(const char* address, const char* name, char* out, size_t room);
/* Escapes a value for an address or a form. Length, or -1. */
long address_escape(const char* in, char* out, size_t room);
/* A text field of a JSON object. Length, or -1 if missing, no text, or too long. Control characters become spaces. */
long json_text(const char* json, size_t n, const char* name, char* out, size_t room);
/* The next element of a JSON array; *at starts at 0. NULL at the end or if it is no array. */
const char* json_element(const char* json, size_t n, size_t* at, size_t* length);
/* A text field of the middle part of a token (not checked: it comes straight from Jagex over HTTPS). */
long token_text(const char* token, const char* name, char* out, size_t room);
#endif
