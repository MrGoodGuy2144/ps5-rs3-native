/* qsort callbacks, setjmp/longjmp, varargs with floats and stack arguments, stdio, locale, environment */
#define _GNU_SOURCE
#include <errno.h>
#include <locale.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int cmp(const void* a, const void* b) { return *(int*)a - *(int*)b; }
static jmp_buf jb; static sigjmp_buf sj;
static void down(int n) { char x[100]; memset(x, n, 100); if (!n) longjmp(jb, 7); down(n - 1); __asm__("" ::"m"(x)); }
static void segv(int s) { siglongjmp(sj, 3); }
static char* fmt(const char* f, ...) { static char b[300]; va_list a; va_start(a, f); vsnprintf(b, 300, f, a); va_end(a); return b; }
int main(void) {
  int v[100]; srand(3); for (int i = 0; i < 100; i++) v[i] = rand() % 1000; qsort(v, 100, 4, cmp);
  int ok = 1; for (int i = 1; i < 100; i++) ok &= v[i - 1] <= v[i]; printf("sorted %d\n", ok);
  volatile int before = 5; int r = setjmp(jb); if (!r) { before = 6; down(10); } printf("longjmp %d %d\n", r, before);
#ifndef CONSOLE /* there the crash report keeps SIGSEGV */
  signal(SIGSEGV, segv); r = sigsetjmp(sj, 1); if (!r) *(volatile int*)8 = 1; printf("signal %d\n", r);
#endif
  puts(fmt("%d %s %.3f %g %Lf %c %d %d %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f", 1, "two", 3.5, 4e9, 5.5L, 'x', 7, 8, 9, 1., 2., 3., 4., 5., 6., 7., 8., 9.));
  int a; float f; char s[20]; printf("%d ", sscanf("12 3.5 word", "%d %f %19s", &a, &f, s)); printf("%d %g %s\n", a, f, s);
  FILE* t = tmpfile(); fprintf(t, "line1\nline2 %d\n", 5); rewind(t); char b[50]; fgets(b, 50, t); fgets(b, 50, t); printf("%s", b); fseek(t, 0, SEEK_END); printf("%ld %d\n", ftell(t), feof(t)); fclose(t);
  printf("%s ", setlocale(LC_ALL, "C")); locale_t l = newlocale(LC_ALL_MASK, "C", 0); printf("%g %s\n", strtod_l("1.25", 0, l), localeconv()->decimal_point); freelocale(l);
  errno = 0; fopen("/nonexistent/x", "r"); printf("errno %d %s\n", errno, strerror(errno));
#ifdef CONSOLE
#define setenv(a, b, c)
#define getenv(a) "yes"
#endif
  setenv("LDR_T", "yes", 1); printf("%s %.6f %.6f\n", getenv("LDR_T"), sin(1.0), powf(2.f, .5f)); fflush(stdout);
  return 0; }
