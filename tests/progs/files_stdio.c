/* Files area on the console: FILE. */
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wchar.h>
#include <locale.h>
static int bad;
#define T(name, c) do { int ok_ = !!(c); printf("%s %s", ok_ ? "PASS" : "FAIL", name); if (!ok_) { ++bad; printf(" (line %d, errno %d)", __LINE__, errno); } puts(""); } while (0)
static char path[64] = "/tmp/stdio-XXXXXX", b[70000];
static FILE* shared;
static void* writer(void* p) { for (int i = 0; i < 2000; ++i) fprintf(shared, "%s-%s\n", (char*)p, (char*)p); return NULL; }
int main(void) {
  close(mkstemp64(path));
  FILE* f = fopen64(path, "w+");
  T("fopen", f != NULL); if (!f) return 1;
  T("fprintf", fprintf(f, "line %d\nsecond %s\n", 1, "line") == 19);
  T("ftell", ftell(f) == 19);
  rewind(f);
  T("fgets", fgets(b, 100, f) && !strcmp(b, "line 1\n") && fgets(b, 4, f) && !strcmp(b, "sec"));
  T("getc and ungetc", getc(f) == 'o' && ungetc('X', f) == 'X' && getc(f) == 'X' && getc(f) == 'n' && ftell(f) == 12);
  T("fseek", !fseek(f, -5, SEEK_END) && fread(b, 1, 100, f) == 5 && !memcmp(b, "line\n", 5));
  T("feof", feof(f) && !ferror(f) && fgetc(f) == EOF); clearerr(f); T("clearerr", !feof(f));
  T("write after read", !fseek(f, 0, SEEK_CUR) && fputs("third\n", f) >= 0 && !fflush(f) && !fseek(f, 0, SEEK_SET) && fread(b, 1, 100, f) == 25);
  T("fclose", !fclose(f));
  f = fopen64(path, "a+"); T("append", f && fputs("4th", f) >= 0 && !fseek(f, 0, SEEK_SET) && fgetc(f) == 'l' && !fclose(f));
  f = fopen64(path, "rb"); T("fread in items", f && fread(b, 5, 100, f) == 5 && feof(f)); fclose(f);
  f = fopen64(path, "r"); errno = 0; T("write to a file for reading", fputc('x', f) == EOF && errno == EBADF && ferror(f)); fclose(f);
  errno = 0; T("fopen, missing", !fopen64("/tmp/no-such-folder/x", "r") && errno == ENOENT);
  f = fopen64(path, "w"); for (int i = 0; i < 70000; ++i) b[i] = (char)(i * 7 + i / 256); T("large fwrite", fwrite(b, 1, 70000, f) == 70000 && fwrite(b, 1, 10, f) == 10 && !fclose(f));
  static char c[70010]; f = fopen64(path, "r"); T("large fread", fread(c, 1, 3, f) == 3 && fread(c + 3, 1, 70007, f) == 70007 && !memcmp(b, c, 70000)); fclose(f);
  f = fopen64(path, "w"); setvbuf(f, NULL, _IONBF, 0); fputs("now", f); FILE* g = fopen64(path, "r"); T("unbuffered", fgets(b, 10, g) && !strcmp(b, "now")); fclose(g); fclose(f);
  f = fopen64(path, "w"); int fd = fileno(f); f = freopen64(path, "w", f); 
#ifdef CONSOLE /* no dup2 there, so the number may change */
  fd = f ? fileno(f) : 0;
#endif
  T("freopen", f && fileno(f) == fd); fclose(f);
  shared = fopen64(path, "w"); pthread_t t[4]; char* names[] = {"aaaa", "bbbb", "cccc", "dddd"};
  for (int i = 0; i < 4; ++i) pthread_create(&t[i], NULL, writer, names[i]); for (int i = 0; i < 4; ++i) pthread_join(t[i], NULL); fclose(shared);
  f = fopen64(path, "r"); int good = 0, mixed = 0; while (fgets(b, 100, f)) if (strlen(b) == 10 && !memcmp(b, b + 5, 4)) ++good; else ++mixed; fclose(f); T("four threads, whole lines", good == 8000 && !mixed);
  setlocale(LC_ALL, "C.UTF-8"); f = fopen64(path, "w"); putwc(0x20ac, f); putwc('a', f); fclose(f); f = fopen64(path, "r"); T("wide characters", getwc(f) == 0x20ac && getwc(f) == 'a' && getwc(f) == WEOF); fclose(f);
  f = tmpfile64(); T("tmpfile", f && fputs("x", f) >= 0 && !fclose(f));
  T("unlink", !unlink(path));
  printf("%d failed\n", bad);
  printf("this line has no end and is still in the buffer at exit");
  return bad != 0;
}
