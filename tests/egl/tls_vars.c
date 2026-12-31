// SPDX-License-Identifier: GPL-3.0-or-later
/* Compiled with -femulated-tls: variables as the driver has them. */
#include <stdint.h>
_Thread_local int zero;
_Thread_local int seven = 7;
_Thread_local struct { char c[200]; } big = {"start"};
_Thread_local _Alignas(64) char wide[64];
#define MANY(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9)
#define V(n) _Thread_local int a##n, b##n, c##n, d##n, e##n, f##n;
MANY(V)
/* Returns the first thing that is wrong, 0 if all is right; leaves other values behind. */
int vars_fresh(int mark) {
  if (zero) return 1;
  if (seven != 7) return 2;
  if (big.c[0] != 's' || big.c[4] != 't' || big.c[199]) return 3;
  if ((uintptr_t)wide % 64) return 4;
#define F(n) if (a##n | b##n | c##n | d##n | e##n | f##n) return 5; a##n = mark + n; b##n = mark - n; c##n = d##n = e##n = f##n = mark ^ n;
  MANY(F)
  zero = seven = mark;
  big.c[199] = (char)mark;
  return 0;
}
int vars_kept(int mark) {
#define K(n) if (a##n != mark + n || b##n != mark - n || f##n != (mark ^ n)) return 6;
  MANY(K)
  return zero == mark && seven == mark && big.c[199] == (char)mark ? 0 : 7;
}
int* vars_seven(void) { return &seven; }
