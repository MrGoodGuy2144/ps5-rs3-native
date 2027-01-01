// SPDX-License-Identifier: GPL-3.0-or-later
/* The same random operations on a FILE of glibc and on one of ours, on two files. */
#include "t.h"
#include <fcntl.h>
#include <locale.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>
#include <wchar.h>
FILE *ps5_fopen64(const char*, const char*), *ps5_freopen64(const char*, const char*, FILE*), *ps5_fdopen(int, const char*), *ps5_tmpfile64(void);
int ps5_fclose(FILE*), ps5_fgetc(FILE*), ps5_ungetc(int, FILE*), ps5_fputc(int, FILE*), ps5_fputs(const char*, FILE*), ps5_fseek(FILE*, long, int), ps5_fseeko64(FILE*, long, int), ps5_fflush(FILE*), ps5_feof(FILE*), ps5_ferror(FILE*), ps5_fileno(FILE*), ps5_setvbuf(FILE*, char*, int, size_t), ps5___fprintf_chk(FILE*, int, const char*, ...), ps5___uflow(FILE*), ps5___printf_chk(int, const char*, ...), ps5_puts(const char*);
char* ps5_fgets(char*, int, FILE*);
size_t ps5_fread(void*, size_t, size_t, FILE*), ps5_fwrite(const void*, size_t, size_t, FILE*);
long ps5_ftell(FILE*), ps5_ftello64(FILE*);
void ps5_clearerr(FILE*), ps5_rewind(FILE*), ps5_perror(const char*), ps5_flockfile(FILE*), ps5_funlockfile(FILE*), ps5_setbuf(FILE*, char*);
wint_t ps5_getwc(FILE*), ps5_putwc(wchar_t, FILE*), ps5_ungetwc(wint_t, FILE*);
char* ps5_setlocale(int, const char*);
extern FILE *ps5_data_stdout, *ps5_data_stderr;

static char A[300], B[300], C[300], x[70000], y[70000], data[70000];
/* The file itself: after the write cache has written everything out. */
size_t cache_step(int64_t, int64_t);
static void settle(void) { while (cache_step(1ll << 40, INT64_MIN)) {} }
static size_t slurp(const char* p, char* to) { settle(); int fd = open(p, O_RDONLY); ssize_t n = fd < 0 ? 0 : read(fd, to, 70000); close(fd); return n < 0 ? 0 : (size_t)n; }
static void same_files(const char* what) { size_t n = slurp(A, x), m = slurp(B, y); CHECK(n == m && !memcmp(x, y, n), "%s: files of %zu and %zu bytes", what, n, m); }
static void prepare(const char* p, size_t n) { settle(); int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0644); if (write(fd, data, n) != (ssize_t)n) abort(); close(fd); }

static void fuzz(void) {
  static const char* const modes[] = {"r", "w", "a", "r+", "w+", "a+", "rb", "r+b", "wbe"};
  const char* mode = modes[rnd() % 9];
  size_t start = rnd() % 3 ? rnd() % 40000 : rnd() % 100;
  prepare(A, start); prepare(B, start);
  FILE *f = fopen(A, mode), *g = ps5_fopen64(B, mode);
  CHECK(f && g);
  if (!f || !g) return;
  static char bf[5000], bg[5000];
  int buffering = (int)(rnd() % 5);
  if (buffering < 3) { size_t n = 1 + rnd() % 5000; int own = rnd() % 2, m[] = {_IOFBF, _IOLBF, _IONBF}; CHECK(setvbuf(f, own ? bf : NULL, m[buffering], own ? n : 0) == ps5_setvbuf(g, own ? bg : NULL, m[buffering], own ? n : 0)); }
  int can_read = *mode == 'r' || strchr(mode, '+'), can_write = *mode != 'r' || strchr(mode, '+'), last = 0, got = 0; /* last: 1 reading, 2 writing */
  char trace[4000]; size_t t = 0;
  for (int i = 0; i < 60 && t < 3900; ++i) {
    int op = (int)(rnd() % 16);
    int reads = op < 5, writes = op >= 5 && op < 10;
    if ((reads && last == 2) || (writes && last == 1)) { t += (size_t)sprintf(trace + t, "seek0 "); fseek(f, 0, SEEK_CUR); ps5_fseek(g, 0, SEEK_CUR); last = 0; got = 0; }
    if (reads && can_read) last = 1;
    if (writes && can_write) last = 2;
    size_t n = rnd() % 4 ? rnd() % 200 : rnd() % 30000;
    long r1 = 0, r2 = 0;
    if (n > 60000 - t) n = 1;
    memset(x, 3, n + 1); memset(y, 3, n + 1);
    errno = GERR = 0;
    switch (op) {
      case 0: case 1: r1 = fgetc(f); r2 = ps5_fgetc(g); got = r1 + 1; break;
      case 2: r1 = (long)fread(x, 1 + n % 3, n / 3, f); r2 = (long)ps5_fread(y, 1 + n % 3, n / 3, g); got = 0; break;
      case 3: r1 = fgets(x, (int)n, f) != NULL; r2 = ps5_fgets(y, (int)n, g) != NULL; got = 0; break;
      case 4: if (!got) continue; /* only the byte that was there: with another one glibc crashes at some later calls (freeing its second buffer) */
        r1 = ungetc(got - 1, f); r2 = ps5_ungetc(got - 1, g); got = 0; break;
      case 5: case 6: r1 = (long)fwrite(data + n, 1, n, f); r2 = (long)ps5_fwrite(data + n, 1, n, g); break;
      case 7: r1 = fputc((int)n, f); r2 = ps5_fputc((int)n, g); break;
      case 8: r1 = fputs("a line\nand more", f) >= 0; r2 = ps5_fputs("a line\nand more", g) >= 0; break;
      case 9: r1 = fprintf(f, "%zu-%s\n%*d", n, "text", (int)(n % 7000), 5); r2 = ps5___fprintf_chk(g, 1, "%zu-%s\n%*d", n, "text", (int)(n % 7000), 5); break;
      case 10: r1 = ftell(f); r2 = ps5_ftell(g); break;
      case 11: case 12: { int w = (int)(rnd() % 3); long off = w == 0 ? (long)n - 3 : (long)(rnd() % 400) - 200; r1 = fseek(f, off, w); r2 = ps5_fseek(g, off, w); if (!r1) last = got = 0; t += (size_t)sprintf(trace + t, "(%ld,%d)", off, w); break; }
      case 13: r1 = fflush(f); r2 = ps5_fflush(g); if (last == 2) last = 0; got = 0; break;
      case 14: if (rnd() % 4) continue; rewind(f); ps5_rewind(g); last = got = 0; break;
      case 15: if (rnd() % 2) continue; clearerr(f); ps5_clearerr(g); break;
    }
    t += (size_t)sprintf(trace + t, "%d:%zu=%ld ", op, n, r1);
    int ok = r1 == r2 && !memcmp(x, y, n + 1) && !feof(f) == !ps5_feof(g) && !ferror(f) == !ps5_ferror(g) && errno == GERR;
    CHECK(ok, "mode %s buffering %d start %zu: %s| ours %ld, eof %d/%d err %d/%d errno %d/%d", mode, buffering, start, trace, r2, feof(f), ps5_feof(g), ferror(f), ps5_ferror(g), errno, GERR);
    if (!ok) break;
  }
  CHECK(!fclose(f) == !ps5_fclose(g));
  same_files(trace);
}
static FILE* shared;
static void* writer(void* p) { for (int i = 0; i < 3000; ++i) { ps5___fprintf_chk(shared, 1, "%s-%s\n", (char*)p, (char*)p); if (i % 100 == 0) { ps5_flockfile(shared); ps5_fputs("[", shared); ps5_fputs("]\n", shared); ps5_funlockfile(shared); } } return NULL; }

int main(void) {
  char dir[] = "/tmp/files-stdio-XXXXXX";
  if (!mkdtemp(dir)) return 1;
  files_set_root(dir);
  sprintf(A, "%s/a", dir); sprintf(B, "%s/b", dir); sprintf(C, "%s/c", dir);
  for (size_t i = 0; i < sizeof data; ++i) data[i] = (char)(rnd() % 30 ? 32 + rnd() % 200 : rnd() % 3 ? '\n' : 0);
  for (int i = 0; i < 12000; ++i) fuzz();

  errno = GERR = 0; CHECK(!fopen("/tmp/no/such", "r") && !ps5_fopen64("/tmp/no/such", "r") && errno == GERR);
  errno = GERR = 0; CHECK(!fopen(A, "q") && !ps5_fopen64(A, "q") && errno == GERR, "%d %d", errno, GERR);
  CHECK(!ps5_fopen64(A, "wx") && GERR == EEXIST);
  FILE *f = ps5_fopen64(B, "w");
  int fd = ps5_fileno(f);
  ps5_fputs("one", f);
  f = ps5_freopen64(C, "w", f);
  CHECK(f && ps5_fileno(f) == fd);
  ps5_fputs("two", f); ps5_fclose(f);
  CHECK(slurp(B, x) == 3 && slurp(C, y) == 3 && !memcmp(x, "one", 3) && !memcmp(y, "two", 3), "freopen");

  fd = open(B, O_RDONLY); f = ps5_fdopen(fd, "r");
  CHECK(ps5_fgetc(f) == 'o' && ps5_fputc('x', f) == EOF && GERR == EBADF && ps5_ferror(f)); /* inline getc of the program: */
  CHECK(f->_IO_read_ptr < f->_IO_read_end && *f->_IO_read_ptr++ == 'n' && ps5_fgetc(f) == 'e' && ps5___uflow(f) == EOF && (f->_flags & _IO_EOF_SEEN));
  ps5_fclose(f); CHECK(fcntl(fd, F_GETFD) == -1);
  GERR = 0; CHECK(!ps5_fdopen(fd, "r") && GERR == EBADF, "%d", GERR);

  f = ps5_tmpfile64(); CHECK(f && ps5_fputs("temporary", f) >= 0); ps5_rewind(f); CHECK(ps5_fgets(x, 100, f) && !strcmp(x, "temporary")); ps5_fclose(f);

  int p[2]; if (pipe(p)) return 1; /* a pipe: no positions */
  f = ps5_fdopen(p[0], "r"); FILE* w = ps5_fdopen(p[1], "w");
  ps5_setvbuf(w, NULL, _IOLBF, 0); ps5_fputs("line\nrest", w);
  CHECK(ps5_fgets(x, 100, f) && !strcmp(x, "line\n")); GERR = 0; CHECK(ps5_ftell(f) == -1 && GERR == ESPIPE);
  ps5_fclose(w); CHECK(ps5_fgets(x, 100, f) && !strcmp(x, "rest") && ps5_feof(f)); ps5_fclose(f);

  /* another byte pushed back, also at the start of the file, does not change the file */
  prepare(B, 100); f = ps5_fopen64(B, "r+"); CHECK(ps5_ungetc('#', f) == '#' && ps5_fgetc(f) == '#' && ps5_ftell(f) == 0 && ps5_fgetc(f) == (unsigned char)data[0]);
  CHECK(ps5_ungetc('!', f) == '!' && ps5_ftell(f) == 0 && ps5_fread(x, 1, 100, f) == 100 && x[0] == '!' && !memcmp(x + 1, data + 1, 99) && !ps5_feof(f)); CHECK(ps5_fgetc(f) == EOF && ps5_ungetc('e', f) == 'e' && !ps5_feof(f) && ps5_fgetc(f) == 'e');
  CHECK(ps5_ungetc('?', f) == '?' && !ps5_fseek(f, 0, SEEK_SET) && ps5_fgetc(f) == (unsigned char)data[0]); ps5_fclose(f); CHECK(slurp(B, x) == 100 && !memcmp(x, data, 100));

  /* the end stays until clearerr, also when the file grows */
  prepare(B, 0); f = ps5_fopen64(B, "r"); CHECK(ps5_fgetc(f) == EOF); prepare(B, 5); CHECK(ps5_fgetc(f) == EOF); ps5_clearerr(f); CHECK(ps5_fgetc(f) == (unsigned char)data[0]); ps5_fclose(f);

  shared = ps5_fopen64(B, "w"); pthread_t th[4]; char* names[] = {"aaaaaaaa", "bbbbbbbb", "cccccccc", "dddddddd"};
  for (int i = 0; i < 4; ++i) pthread_create(&th[i], NULL, writer, names[i]);
  for (int i = 0; i < 4; ++i) pthread_join(th[i], NULL);
  ps5_fclose(shared);
  settle(); FILE* r = fopen(B, "r"); int lines = 0, marks = 0, bad = 0;
  while (fgets(x, 100, r)) { if (!strcmp(x, "[]\n")) ++marks; else if (strlen(x) == 18 && !memcmp(x, x + 9, 8)) ++lines; else ++bad; }
  fclose(r); CHECK(lines == 12000 && marks == 120 && !bad, "threads: %d lines, %d marks, %d mixed", lines, marks, bad);

  setlocale(LC_ALL, "C.UTF-8"); ps5_setlocale(LC_ALL, "C.UTF-8");
  static const wchar_t text[] = L"a\x20ac\x1f600z\xe9";
  FILE* g = ps5_fopen64(B, "w"); f = fopen(A, "w"); for (int i = 0; text[i]; ++i) CHECK(putwc(text[i], f) == ps5_putwc(text[i], g)); fclose(f); ps5_fclose(g); same_files("wide");
  g = ps5_fopen64(B, "r"); for (int i = 0; text[i]; ++i) { CHECK(ps5_getwc(g) == (wint_t)text[i]); CHECK(ps5_ungetwc((wint_t)text[i], g) == (wint_t)text[i] && ps5_getwc(g) == (wint_t)text[i]); } CHECK(ps5_getwc(g) == WEOF && ps5_feof(g)); ps5_fclose(g);

  /* stdout, and what is flushed at exit */
  fflush(stdout); int keep = dup(1); int out = open(B, O_WRONLY | O_CREAT | O_TRUNC, 0644); dup2(out, 1);
  ps5___printf_chk(1, "to %s\n", "stdout"); ps5_puts("second"); struct stat st; fstat(out, &st);
  files_flush_all(); dup2(keep, 1); size_t n = slurp(B, x);
  CHECK(st.st_size == 0 && n == 17 && !memcmp(x, "to stdout\nsecond\n", n), "%zu", n);
  fflush(stderr); keep = dup(2); lseek(out, 0, SEEK_SET); dup2(out, 2); GERR = ENOENT; ps5_perror("name"); dup2(keep, 2); slurp(B, x); CHECK(!memcmp(x, "name: No such file or directory\n", 32));
  CHECK(ps5_fflush(NULL) == 0);
  char cmd[400]; snprintf(cmd, sizeof cmd, "rm -r '%s'", dir); if (system(cmd)) return 1;
  return done("stdio");
}
