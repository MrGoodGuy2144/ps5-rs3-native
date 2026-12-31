// SPDX-License-Identifier: GPL-3.0-or-later
#include "t.h"
#include <libgen.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>
void *ps5_memcpy(void*, const void*, size_t), *ps5_memmove(void*, const void*, size_t), *ps5_memset(void*, int, size_t), *ps5_memchr(const void*, int, size_t);
int ps5_memcmp(const void*, const void*, size_t), ps5_strcmp(const char*, const char*), ps5_strncmp(const char*, const char*, size_t), ps5_strcasecmp(const char*, const char*), ps5_strncasecmp(const char*, const char*, size_t);
size_t ps5_strlen(const char*), ps5_strspn(const char*, const char*), ps5_strcspn(const char*, const char*), ps5_strnlen(const char*, size_t), ps5___strxfrm_l(char*, const char*, size_t, void*);
char *ps5_strchr(const char*, int), *ps5_strrchr(const char*, int), *ps5_strstr(const char*, const char*), *ps5_strpbrk(const char*, const char*), *ps5_strcpy(char*, const char*), *ps5_stpcpy(char*, const char*), *ps5_strncpy(char*, const char*, size_t),
  *ps5_strcat(char*, const char*), *ps5_strdup(const char*), *ps5_strtok_r(char*, const char*, char**), *ps5_strerror(int), *ps5_strerror_r(int, char*, size_t), *ps5_strsignal(int), *ps5___xpg_basename(char*), *ps5___memcpy_chk(void*, const void*, size_t, size_t), *ps5___strcat_chk(char*, const char*, size_t);
int ps5___xpg_strerror_r(int, char*, size_t), ps5_rand(void);
void ps5_srand(unsigned), ps5_qsort(void*, size_t, size_t, int (*)(const void*, const void*));
size_t ps5_wcslen(const wchar_t*);
int ps5_wcscmp(const wchar_t*, const wchar_t*);
wchar_t *ps5_wmemchr(const wchar_t*, wchar_t, size_t), *ps5_wmemset(wchar_t*, wchar_t, size_t);
int __xpg_strerror_r(int, char*, size_t);
#define SGN(x) (((x) > 0) - ((x) < 0))

static int by_key(const void* a, const void* b) { return *(const uint8_t*)a - *(const uint8_t*)b; }
static double seconds(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + 1e-9 * (double)t.tv_nsec; }

int main(int argc, char** argv) {
  (void)argv;
  /* two pages, the one after each is not readable */
  char* g = mmap(NULL, 6 * 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  mprotect(g + 2 * 4096, 4096, PROT_NONE);
  mprotect(g + 5 * 4096, 4096, PROT_NONE);
  char *A = g + 2 * 4096, *B = g + 5 * 4096; /* ends */
  static char x[9000], y[9000];

  for (int i = 0; i < 200000; ++i) { /* memory, also at the end of a page */
    size_t n = rnd() % (rnd() % 4 ? 300 : 4000), da = rnd() % 70, db = rnd() % 70;
    char *p = A - n - da, *q = B - n - db;
    for (size_t k = 0; k < n; k += 8) { uint64_t r = rnd(); memcpy(p + k, &r, n - k < 8 ? n - k : 8); }
    memset(q - 1, 7, n + 2 <= n + 1 + db ? n + 2 : n + 1);
    CHECK(ps5_memcpy(q, p, n) == q && !memcmp(p, q, n) && q[-1] == 7 && (!db || q[n] == 7), "memcpy n=%zu", n);
    CHECK(!ps5_memcmp(p, q, n), "memcmp equal n=%zu", n);
    if (n) {
      size_t k = rnd() % n;
      q[k] ^= (char)(1 + rnd() % 255);
      CHECK(SGN(ps5_memcmp(p, q, n)) == SGN(memcmp(p, q, n)), "memcmp n=%zu at %zu", n, k);
      int c = p[rnd() % n];
      CHECK(ps5_memchr(p, c, n) == memchr(p, c, n), "memchr n=%zu", n);
      CHECK(ps5_memchr(p, 300 + c, k) == memchr(p, 300 + c, k), "memchr limit");
    }
    CHECK(ps5_memset(q, (int)n, n) == q && (n == 0 || (q[0] == (char)n && q[n - 1] == (char)n && !memcmp(q, q + 1, n - 1))) && q[-1] == 7 && (!db || q[n] == 7), "memset n=%zu", n);
    size_t from = rnd() % 400, to = rnd() % 400;
    memcpy(x, g, 5000); memcpy(y, g, 5000);
    memmove(x + to, x + from, n); ps5_memmove(y + to, y + from, n);
    CHECK(!memcmp(x, y, 5000), "memmove n=%zu %zu -> %zu", n, from, to);
  }
  for (int i = 0; i < 300000; ++i) { /* strings that end right before the forbidden page */
    size_t n = rnd() % 200, m = rnd() % 4 ? n : rnd() % 200;
    char *p = A - n - 1 - (rnd() % 2 ? rnd() % 40 : 0), *q = B - m - 1 - (rnd() % 2 ? rnd() % 40 : 0);
    int range = rnd() % 2 ? 2 : 250;
    for (size_t k = 0; k < n; ++k) p[k] = (char)(1 + rnd() % (unsigned)range + (range == 2 ? 'a' : 0));
    for (size_t k = 0; k < m; ++k) q[k] = k < n && rnd() % 64 ? p[k] : (char)(1 + rnd() % 255);
    p[n] = q[m] = 0;
    CHECK(ps5_strlen(p) == n, "strlen %zu", n);
    CHECK(SGN(ps5_strcmp(p, q)) == SGN(strcmp(p, q)), "strcmp %zu %zu", n, m);
    size_t lim = rnd() % 210;
    CHECK(SGN(ps5_strncmp(p, q, lim)) == SGN(strncmp(p, q, lim)), "strncmp %zu", lim);
    CHECK(SGN(ps5_strcasecmp(p, q)) == SGN(strcasecmp(p, q)) && SGN(ps5_strncasecmp(p, q, lim)) == SGN(strncasecmp(p, q, lim)), "strcasecmp");
    int c = rnd() % 8 ? 'b' : 0;
    CHECK(ps5_strchr(p, c) == strchr(p, c) && ps5_strrchr(p, c) == strrchr(p, c), "strchr");
    CHECK(ps5_strnlen(p, lim) == strnlen(p, lim));
    char set[4] = {(char)(1 + rnd() % 255), 'a', (char)(1 + rnd() % 255), 0};
    CHECK(ps5_strspn(p, set) == strspn(p, set) && ps5_strcspn(p, set) == strcspn(p, set) && ps5_strpbrk(p, set) == strpbrk(p, set), "strspn");
    size_t at = n ? rnd() % n : 0, len = n - at < 6 ? n - at : rnd() % 6;
    char part[8] = {0};
    memcpy(part, p + at, len);
    CHECK(ps5_strstr(p, part) == strstr(p, part), "strstr");
    if (i % 4) continue;
    memset(x, 1, 600); memset(y, 1, 600);
    CHECK(stpcpy(x, p) - x == ps5_stpcpy(y, p) - y); strcat(x, q); ps5_strcat(y, q); CHECK(!memcmp(x, y, 600), "strcat");
    strncpy(x, q, lim); ps5_strncpy(y, q, lim); CHECK(!memcmp(x, y, 600), "strncpy"); ps5_strcpy(y, p); CHECK(!strcmp(y, p));
    size_t r1 = strxfrm(x, p, lim), r2 = ps5___strxfrm_l(y, p, lim, NULL); CHECK(r1 == r2 && (r1 >= lim || !strcmp(x, y)), "strxfrm");
  }
  char t1[] = ";;a;b,,c;", t2[] = ";;a;b,,c;", *s1, *s2, *r1 = strtok_r(t1, ";,", &s1), *r2 = ps5_strtok_r(t2, ";,", &s2);
  for (int i = 0; i < 6; ++i) { CHECK(!r1 == !r2 && (!r1 || !strcmp(r1, r2))); r1 = strtok_r(NULL, ";,", &s1); r2 = ps5_strtok_r(NULL, ";,", &s2); }
  char* d = ps5_strdup("copy"); CHECK(!strcmp(d, "copy")); free(d);

  for (int e = -2; e < 140; ++e) {
    CHECK(!strcmp(strerror(e), ps5_strerror(e)), "%d: %s", e, ps5_strerror(e));
    CHECK(!strcmp(strerror_r(e, x, 40), ps5_strerror_r(e, y, 40)));
    int a = __xpg_strerror_r(e, x, 20), b = ps5___xpg_strerror_r(e, y, 20);
    CHECK(a == b && !strcmp(x, y), "%d: %d %s, ours %d %s", e, a, x, b, y);
  }
  for (int s = -1; s < 70; ++s) if (s != 32 && s != 33) CHECK(!strcmp(strsignal(s), ps5_strsignal(s)), "signal %d: %s, ours %s", s, strsignal(s), ps5_strsignal(s));
  static const char* const paths[] = {"", "/", "//", "a", "a/", "/a", "/a/b", "a//b//", "///", "."};
  for (int i = 0; i < 10; ++i) { strcpy(x, paths[i]); strcpy(y, paths[i]); CHECK(!strcmp(basename(x), ps5___xpg_basename(y)), "basename %s", paths[i]); }

  for (int r = 0; r < 300; ++r) { /* sorting: also the order of equal elements */
    size_t n = rnd() % 300, w = 1 + rnd() % 20;
    for (size_t k = 0; k < n * w; ++k) x[k] = y[k] = (char)(rnd() % 16);
    uint8_t* done1 = (uint8_t*)y;
    ps5_qsort(done1, n, w, by_key);
    for (size_t i = 1; i < n; ++i) for (size_t j = i; j && by_key(x + (j - 1) * w, x + j * w) > 0; --j) for (size_t k = 0; k < w; ++k) { char c = x[j * w + k]; x[j * w + k] = x[(j - 1) * w + k]; x[(j - 1) * w + k] = c; }
    CHECK(!memcmp(x, y, n * w), "qsort n=%zu w=%zu", n, w);
  }
  CHECK(ps5_rand() == rand());
  for (unsigned s = 0; s < 50; ++s) { srand(s * 77777777u); ps5_srand(s * 77777777u); for (int i = 0; i < 100; ++i) CHECK(rand() == ps5_rand(), "seed %u", s); }

  CHECK(ps5_wcslen(L"abc") == 3 && ps5_wcscmp(L"ab", L"ac") < 0 && ps5_wcscmp(L"b", L"ab") > 0 && !ps5_wcscmp(L"x", L"x"));
  wchar_t w[5]; CHECK(ps5_wmemset(w, L'z', 5) == w && w[4] == L'z' && ps5_wmemchr(w, L'z', 5) == w && !ps5_wmemchr(w, L'q', 5));

  /* a write past the end has to stop the program */
  fflush(stdout);
  for (int i = 0; i < 2; ++i) {
    pid_t p = fork();
    if (!p) { freopen("/dev/null", "w", stderr); if (i) ps5___memcpy_chk(x, y, 11, 10); else { strcpy(x, "12345"); ps5___strcat_chk(x, "67890", 10); } _exit(0); }
    int st; waitpid(p, &st, 0); CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 99);
  }
  if (argc > 1) /* speed, for information */
    for (size_t n = 8; n <= 1 << 22; n *= 8) {
      static char u[(1 << 22) + 64], v[(1 << 22) + 64];
      memset(u, 'a', n);
      int loops = (int)(400000000 / (n + 60));
      double t0 = seconds(); for (int i = 0; i < loops; ++i) { memcpy(v + 3, u, n); __asm__ volatile("" ::: "memory"); }
      double t3 = seconds(); for (int i = 0; i < loops; ++i) { ps5_memcpy(v + 3, u, n); __asm__ volatile("" ::: "memory"); }
      double t4 = seconds(); u[n] = 0; size_t sum = 0; for (int i = 0; i < loops; ++i) { sum += strlen(u); __asm__ volatile("" ::: "memory"); }
      double t5 = seconds(); for (int i = 0; i < loops; ++i) { sum += ps5_strlen(u); __asm__ volatile("" ::: "memory"); }
      double t6 = seconds();
      printf("%8zu bytes: memcpy glibc %.1f ns, ours %.1f ns; strlen glibc %.1f ns, ours %.1f ns %s\n", n, (t3 - t0) / loops * 1e9, (t4 - t3) / loops * 1e9, (t5 - t4) / loops * 1e9, (t6 - t5) / loops * 1e9, sum ? "" : "-");
    }
  return done("string");
}
