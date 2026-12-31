// SPDX-License-Identifier: GPL-3.0-or-later
/* The other string functions, wide memory functions, sorting, random numbers,
 * error texts, message catalogues (none), syslog (dropped). */
#include "files_internal.h"

_Noreturn void files_overflow(const char* f) { core_die("the program would write past the end of a buffer (%s)", f); }
#define CHECK(need, room, name) do { if (__builtin_expect((size_t)(need) > (size_t)(room), 0)) files_overflow(name); } while (0)

size_t files_strnlen(const char* s, size_t n) { const char* e = ps5_memchr(s, 0, n); return e ? (size_t)(e - s) : n; }
char* G(strcpy)(char* restrict d, const char* restrict s) { return ps5_memcpy(d, s, ps5_strlen(s) + 1); }
char* G(stpcpy)(char* restrict d, const char* restrict s) { size_t n = ps5_strlen(s); ps5_memcpy(d, s, n + 1); return d + n; }
char* G(strcat)(char* restrict d, const char* restrict s) { G(strcpy)(d + ps5_strlen(d), s); return d; }
char* G(strncpy)(char* restrict d, const char* restrict s, size_t n) {
  size_t l = files_strnlen(s, n);
  ps5_memcpy(d, s, l);
  ps5_memset(d + l, 0, n - l);
  return d;
}
char* G(strrchr)(const char* s, int c) {
  const char* found = NULL;
  if (!(char)c) return (char*)s + ps5_strlen(s);
  while ((s = ps5_strchr(s, c))) found = s++;
  return (char*)found;
}
char* G(strdup)(const char* s) {
  size_t n = ps5_strlen(s) + 1;
  char* p = ps5_malloc(n);
  return p ? ps5_memcpy(p, s, n) : NULL; /* the heap sets ENOMEM */
}
static size_t span(const char* s, const char* set, int in) {
  uint8_t has[256] = {0};
  for (; *set; ++set) has[(uint8_t)*set] = 1;
  size_t i = 0;
  while (s[i] && has[(uint8_t)s[i]] == in) ++i;
  return i;
}
size_t G(strspn)(const char* s, const char* set) { return span(s, set, 1); }
size_t G(strcspn)(const char* s, const char* set) { return span(s, set, 0); }
char* G(strpbrk)(const char* s, const char* set) { s += span(s, set, 0); return *s ? (char*)s : NULL; }
char* G(strtok_r)(char* restrict s, const char* restrict sep, char** restrict save) {
  if (!s) s = *save;
  s += span(s, sep, 1);
  if (!*s) { *save = s; return NULL; }
  char* end = s + span(s, sep, 0);
  if (*end) *end++ = 0;
  *save = end;
  return s;
}
char* G(strstr)(const char* s, const char* what) {
  size_t n = ps5_strlen(what);
  if (!n) return (char*)s;
  size_t left = ps5_strlen(s);
  while (left >= n) {
    const char* p = ps5_memchr(s, what[0], left - n + 1);
    if (!p) return NULL;
    if (!ps5_memcmp(p, what, n)) return (char*)p;
    left -= (size_t)(p + 1 - s);
    s = p + 1;
  }
  return NULL;
}
int G(strncasecmp)(const char* a, const char* b, size_t n) {
  for (; n; --n, ++a, ++b) {
    int x = c_lower((uint8_t)*a), y = c_lower((uint8_t)*b);
    if (x != y || !x) return x - y;
  }
  return 0;
}
int G(strcasecmp)(const char* a, const char* b) { return G(strncasecmp)(a, b, SIZE_MAX); }

/* ---- the _chk variants: `room` is the size of the target ---- */
void* G(__memcpy_chk)(void* d, const void* s, size_t n, size_t room) { CHECK(n, room, "memcpy"); return ps5_memcpy(d, s, n); }
void* G(__memmove_chk)(void* d, const void* s, size_t n, size_t room) { CHECK(n, room, "memmove"); return ps5_memmove(d, s, n); }
void* G(__memset_chk)(void* d, int c, size_t n, size_t room) { CHECK(n, room, "memset"); return ps5_memset(d, c, n); }
char* G(__strcpy_chk)(char* d, const char* s, size_t room) { size_t n = ps5_strlen(s) + 1; CHECK(n, room, "strcpy"); return ps5_memcpy(d, s, n); }
char* G(__strncpy_chk)(char* d, const char* s, size_t n, size_t room) { CHECK(n, room, "strncpy"); return G(strncpy)(d, s, n); }
char* G(__strcat_chk)(char* d, const char* s, size_t room) {
  size_t a = ps5_strlen(d), n = ps5_strlen(s) + 1;
  CHECK(a + n, room, "strcat");
  ps5_memcpy(d + a, s, n);
  return d;
}

/* ---- sorting order of the C and C.UTF-8 locales: byte / code point order ---- */
int G(strcoll)(const char* a, const char* b) { return ps5_strcmp(a, b); }
int G(__strcoll_l)(const char* a, const char* b, void* l) { (void)l; return ps5_strcmp(a, b); }
size_t G(__strxfrm_l)(char* restrict d, const char* restrict s, size_t n, void* l) {
  (void)l;
  size_t len = ps5_strlen(s);
  if (n) { size_t c = len < n ? len : n - 1; ps5_memcpy(d, s, c); if (len < n) d[c] = 0; else d[c] = s[c]; }
  return len;
}

/* ---- wide memory ---- */
size_t G(wcslen)(const int32_t* s) { size_t n = 0; while (s[n]) ++n; return n; }
int G(wcscmp)(const int32_t* a, const int32_t* b) {
  while (*a == *b && *a) ++a, ++b;
  return *a < *b ? -1 : *a > *b;
}
int G(__wcscoll_l)(const int32_t* a, const int32_t* b, void* l) { (void)l; return G(wcscmp)(a, b); }
size_t G(__wcsxfrm_l)(int32_t* restrict d, const int32_t* restrict s, size_t n, void* l) {
  (void)l;
  size_t len = G(wcslen)(s);
  if (n) { size_t c = len < n ? len + 1 : n; ps5_memcpy(d, s, c * 4); }
  return len;
}
int32_t* G(wmemchr)(const int32_t* s, int32_t c, size_t n) { for (; n; --n, ++s) if (*s == c) return (int32_t*)s; return NULL; }
int32_t* G(wmemcpy)(int32_t* restrict d, const int32_t* restrict s, size_t n) { return ps5_memcpy(d, s, n * 4); }
int32_t* G(wmemmove)(int32_t* d, const int32_t* s, size_t n) { return ps5_memmove(d, s, n * 4); }
int32_t* G(wmemset)(int32_t* d, int32_t c, size_t n) { for (size_t i = 0; i < n; ++i) d[i] = c; return d; }

/* ---- qsort: a merge sort like glibc's, so equal elements keep their order ---- */
typedef int (*compare_fn)(const void*, const void*);
static void merge_sort(uint8_t* a, size_t n, size_t w, compare_fn cmp, uint8_t* tmp) {
  if (n < 2) return;
  size_t half = n / 2;
  uint8_t *l = a, *r = a + half * w, *l_end = r, *r_end = a + n * w, *t = tmp;
  merge_sort(l, half, w, cmp, tmp);
  merge_sort(r, n - half, w, cmp, tmp);
  while (l < l_end && r < r_end) {
    uint8_t** from = cmp(l, r) <= 0 ? &l : &r;
    ps5_memcpy(t, *from, w);
    *from += w;
    t += w;
  }
  ps5_memcpy(t, l, (size_t)(l_end - l)); /* what is left on the right is already in place */
  t += l_end - l;
  ps5_memcpy(a, tmp, (size_t)(t - tmp));
}
void G(qsort)(void* base, size_t n, size_t w, compare_fn cmp) {
  size_t bytes;
  if (n < 2 || !w || __builtin_mul_overflow(n, w, &bytes)) return;
  uint8_t small[1024];
  uint8_t* tmp = bytes <= sizeof small ? small : ps5_malloc(bytes);
  if (!tmp) { /* no memory: slow, but in place and stable */
    uint8_t* a = base;
    for (size_t i = 1; i < n; ++i)
      for (uint8_t* p = a + i * w; p > a && cmp(p - w, p) > 0; p -= w)
        for (size_t k = 0; k < w; ++k) { uint8_t x = p[k]; p[k] = p[(ptrdiff_t)k - (ptrdiff_t)w]; p[(ptrdiff_t)k - (ptrdiff_t)w] = x; }
    return;
  }
  merge_sort(base, n, w, cmp, tmp);
  if (tmp != small) ps5_free(tmp);
}
void* G(bsearch)(const void* key, const void* base, size_t n, size_t w, compare_fn cmp) {
  const uint8_t* a = base;
  while (n) {
    const uint8_t* mid = a + n / 2 * w;
    int c = cmp(key, mid);
    if (!c) return (void*)mid;
    if (c > 0) { a = mid + w; n -= n / 2 + 1; } else n /= 2;
  }
  return NULL;
}

/* ---- rand: glibc's additive generator, same numbers for the same seed ---- */
static pthread_mutex_t rand_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t rand_state[31];
static int rand_at = -1;
static uint32_t rand_next(void) {
  uint32_t v = rand_state[rand_at] += rand_state[(rand_at + 28) % 31];
  rand_at = (rand_at + 1) % 31;
  return v >> 1;
}
static void rand_seed(unsigned seed) {
  int32_t x = seed ? (int32_t)seed : 1;
  rand_state[0] = (uint32_t)x;
  for (int i = 1; i < 31; ++i) {
    int64_t y = 16807ll * (x % 127773) - 2836ll * (x / 127773);
    x = (int32_t)(y < 0 ? y + 2147483647 : y);
    rand_state[i] = (uint32_t)x;
  }
  rand_at = 0;
  for (int i = 0; i < 310; ++i) rand_next();
}
void G(srand)(unsigned seed) { pthread_mutex_lock(&rand_lock); rand_seed(seed); pthread_mutex_unlock(&rand_lock); }
int G(rand)(void) {
  pthread_mutex_lock(&rand_lock);
  if (rand_at < 0) rand_seed(1);
  int r = (int)rand_next();
  pthread_mutex_unlock(&rand_lock);
  return r;
}

/* ---- error and signal texts ---- */
static const char* const errors[] = {
#include "files_errors.inc"
};
static const char* const signals[] = {
#include "files_signals.inc"
};
const char* files_strerror(int e) { return e >= 0 && (size_t)e < sizeof errors / sizeof *errors ? errors[e] : NULL; }
char* G(strerror_r)(int e, char* buf, size_t n) { /* GNU variant: may ignore buf */
  const char* s = files_strerror(e);
  if (s) return (char*)s;
  ps5_snprintf(buf, n, "Unknown error %d", e);
  return buf;
}
char* G(strerror)(int e) { return G(strerror_r)(e, files_scratch()->error, sizeof files_scratch()->error); }
int G(__xpg_strerror_r)(int e, char* buf, size_t n) {
  char tmp[64];
  const char* s = G(strerror_r)(e, tmp, sizeof tmp);
  size_t len = ps5_strlen(s);
  if (n) { size_t c = len < n ? len : n - 1; ps5_memcpy(buf, s, c); buf[c] = 0; }
  if (s == tmp) return LINUX_EINVAL;
  return len < n ? 0 : LINUX_ERANGE;
}
char* G(strsignal)(int sig) {
  char* buf = files_scratch()->signal;
  if (sig > 0 && (size_t)sig < sizeof signals / sizeof *signals && signals[sig]) return (char*)signals[sig];
  if (sig >= 34 && sig <= 64) ps5_snprintf(buf, 64, "Real-time signal %d", sig - 34);
  else ps5_snprintf(buf, 64, "Unknown signal %d", sig);
  return buf;
}

/* ---- no message catalogues: the text itself is the translation ---- */
char* G(gettext)(const char* id) { return (char*)id; }
char* G(dgettext)(const char* domain, const char* id) { (void)domain; return (char*)id; }
char* G(bind_textdomain_codeset)(const char* domain, const char* codeset) { return domain && *domain ? (char*)codeset : NULL; }

/* ---- there is no system log ---- */
void G(openlog)(const char* ident, int option, int facility) { (void)ident; (void)option; (void)facility; }
void G(closelog)(void) {}
void G(__syslog_chk)(int priority, int flag, const char* fmt, ...) {
  (void)priority; (void)flag; (void)fmt;
  CORE_LOG_ONCE("the program writes to the system log; dropped");
}

/* basename() of libgen.h: changes its argument. */
char* G(__xpg_basename)(char* s) {
  if (!s || !*s) return (char*)".";
  size_t n = ps5_strlen(s);
  while (n > 1 && s[n - 1] == '/') s[--n] = 0;
  if (n == 1 && *s == '/') return s;
  char* slash = G(strrchr)(s, '/');
  return slash ? slash + 1 : s;
}
