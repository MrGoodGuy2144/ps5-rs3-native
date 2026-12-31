/* Not from musl: what fmodl.c, scalbnl.c and frexpl.c need. */
#pragma once
#include <float.h>
#include <stdint.h>
union ldshape { long double f; struct { uint64_t m; uint16_t se; } i; };
