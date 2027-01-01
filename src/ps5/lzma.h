// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef LZMA_H
#define LZMA_H
#include <stddef.h>
#include <stdint.h>
/* Unpacks a whole .lzma file ("LZMA alone", how Jagex packs the client). size: the unpacked size its header names, 0 if
 * it is no such file. unpack: 0 if exactly that many bytes came out; *done counts them meanwhile. */
size_t lzma_size(const uint8_t* in, size_t n);
int lzma_unpack(const uint8_t* in, size_t n, uint8_t* out, size_t size, size_t* done);
uint32_t crc32_more(uint32_t crc, const uint8_t* p, size_t n); /* start with 0 */
#endif
