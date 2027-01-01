// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef EGL_MEMCMP_H
#define EGL_MEMCMP_H
#include <stddef.h>
/* memcmp for the graphics driver: the console's own one took a tenth of the driver's time. */
int gldrv_memcmp(const void* a, const void* b, size_t n);
#endif
