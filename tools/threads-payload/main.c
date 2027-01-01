// SPDX-License-Identifier: GPL-3.0-or-later
/* Saves the system's own list of processes and threads (sysctl only, no kernel memory) three times, half a
 * second apart, to /data/rs3-native/threads-N.bin. tools/threads-payload/read.py shows it. */
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>
static int has(const char* p, int n, const char* w) {
  size_t k = strlen(w);
  for (int i = 0; i + (int)k <= n; ++i) if (!memcmp(p + i, w, k)) return 1;
  return 0;
}
static int save(const char* name, int op, int arg) {
  int mib[4] = {1, 14, op, arg}; /* kern.proc */
  size_t n = 0;
  char p[96];
  int e = sysctl(mib, 4, NULL, &n, NULL, 0) ? errno : 0;
  n += n / 4 + 4096;
  char* b = malloc(n);
  if (!e && sysctl(mib, 4, b, &n, NULL, 0)) e = errno;
  snprintf(p, sizeof p, "/data/rs3-native/threads-%s.bin", name);
  int f = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0666);
  if (f < 0) return printf("open: %d\n", errno);
  if (e) { n = (size_t)snprintf(b, 64, "error %d", e); }
  write(f, b, n);
  close(f);
  free(b);
  return e;
}
int main(int argc, char** argv) {
  (void)argc; (void)argv;
  int mib[4] = {1, 14, 8, 0}; /* every process, to find the app */
  size_t n = 0;
  save("processes", 8, 0);
  if (sysctl(mib, 4, NULL, &n, NULL, 0)) return 1;
  n += n / 4;
  char* b = malloc(n);
  if (!b || sysctl(mib, 4, b, &n, NULL, 0)) return 2;
  int app = 0;
  for (char* p = b; p < b + n && *(int*)p > 0; p += *(int*)p) if (has(p, *(int*)p, "eboot.bin")) app = *(int*)(p + 72);
  printf("app %d\n", app);
  for (int k = 0; k < 3; ++k) { /* the whole list again: CPU time used in between */
    char name[8] = {(char)('0' + k)};
    save(name, 8, 0);
    usleep(1000000);
  }
  return 0;
}
