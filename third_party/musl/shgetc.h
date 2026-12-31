/* Not from musl: a string reader with the interface that floatscan.c and
 * intscan.c expect (musl's own version works on its FILE). */
#pragma once
#include <stddef.h>
struct scan_src {
	const unsigned char *rpos, *rend; /* rend NULL: up to the terminating zero, which reads as 0 */
	ptrdiff_t shlim, shcnt;           /* shlim: field width, 0 = none, -1 = the last read failed */
};
#define FILE struct scan_src
static inline void shlim(FILE *f, ptrdiff_t lim) { f->shlim = lim; f->shcnt = 0; }
static inline int shgetc(FILE *f)
{
	if (f->shlim < 0 || (f->shlim && f->shcnt >= f->shlim) || (f->rend && f->rpos >= f->rend)) {
		f->shlim = -1;
		return -1;
	}
	f->shcnt++;
	return *f->rpos++;
}
static inline void shunget(FILE *f) { if (f->shlim >= 0) f->rpos--, f->shcnt--; }
#define shcnt(f) ((f)->shcnt)
