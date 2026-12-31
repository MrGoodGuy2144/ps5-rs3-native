// SPDX-License-Identifier: GPL-3.0-or-later
/* All fragments, included twice by imports_ps5.c. */
#define AREA "core"
#include "core.def"
#undef AREA
#define AREA "threads"
#include "threads.def"
#undef AREA
#define AREA "net"
#include "net.def"
#undef AREA
#define AREA "files"
#include "files.def"
#undef AREA
#define AREA "sdl"
#include "sdl.def"
#undef AREA
#define AREA "egl"
#include "egl.def"
#undef AREA
