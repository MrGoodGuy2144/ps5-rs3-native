// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "core.h"
#include "egl_local.h"
extern EGLSurface pc_screen;   /* the stand-in for the screen, once it exists */
extern int pc_width, pc_height, pc_hz, pc_entered, pc_debug, pc_stubs, pc_fail_screen;
extern int pc_later, pc_laters; /* 1: pictures go the way of the second thread; how many did */
extern const char* pc_direct;  /* RS3N_DIRECT */
