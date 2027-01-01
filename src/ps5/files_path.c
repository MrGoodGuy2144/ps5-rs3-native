// SPDX-License-Identifier: GPL-3.0-or-later
/* Paths of the Linux program -> paths of the console.
 *
 *   <root>/...  and its parent folders   the same path
 *   /tmp, /var/tmp, /dev/shm             <root>/tmp
 *   /proc/self/exe                       the program itself
 *   /dev/null, zero, random, urandom     our own devices, see files_fd.c
 *   everything else (/etc, /usr, ...)    <root>/root/<path>
 *
 * <root> is /data/rs3-native. So a file that the program expects in the system,
 * like /etc/ssl/certs/ca-certificates.crt, is put into <root>/root/etc/ssl/certs.
 * Only the list of certificate authorities comes with the app, if it is not there.
 * Each path outside <root> is logged once. */
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include "files.h"
#include "files_internal.h"

static char root[256] = "/data/rs3-native", cwd[1024] = "/data/rs3-native/home";
void files_set_root(const char* dir) {
  ps5_snprintf(root, sizeof root, "%s", dir);
  ps5_snprintf(cwd, sizeof cwd, "%s/home", dir);
}
void files_set_cwd(const char* dir) { ps5_snprintf(cwd, sizeof cwd, "%s", dir); }

/* Is `path` equal to `dir` or below it? */
static int below(const char* path, const char* dir) {
  size_t n = ps5_strlen(dir);
  return !ps5_strncmp(path, dir, n) && (!path[n] || path[n] == '/');
}
/* Removes "//", "/./" and "x/.."; keeps one slash at the end, which means "a folder". */
static void clean(const char* in, char* out) {
  size_t n = 0;
  while (*in) {
    while (*in == '/') ++in;
    size_t len = ps5_strcspn(in, "/");
    if (!len) { out[n++] = '/'; break; }
    if (len == 2 && in[0] == '.' && in[1] == '.') { while (n && out[--n] != '/') {} }
    else if (!(len == 1 && *in == '.')) { out[n++] = '/'; ps5_memcpy(out + n, in, len); n += len; }
    in += len;
  }
  if (!n) out[n++] = '/';
  out[n] = 0;
}
static void log_once(const char* path, const char* to) {
  static uint32_t seen[128];
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  uint32_t h = 2166136261u;
  for (const char* p = path; *p; ++p) h = (h ^ (uint8_t)*p) * 16777619u;
  int fresh = 0;
  pthread_mutex_lock(&lock);
  for (int i = 0; i < 128; ++i) {
    if (seen[i] == h) break;
    if (!seen[i]) { seen[i] = h; fresh = 1; break; }
  }
  pthread_mutex_unlock(&lock);
  if (fresh) core_log("system path %.200s -> %.200s", path, to);
}
static void make_folders(void) {
  static int done;
  static const char* const names[] = {"tmp", "root", "home"};
  char p[300];
  if (__atomic_load_n(&done, __ATOMIC_ACQUIRE)) return;
  for (int i = 0; i < 3; ++i) { ps5_snprintf(p, sizeof p, "%s/%s", root, names[i]); mkdir(p, 0777); }
  __atomic_store_n(&done, 1, __ATOMIC_RELEASE);
}
/* /etc/machine-id is made up once and then stays. */
static void make_machine_id(const char* file) {
  uint8_t r[16];
  char dir[300], text[34];
  struct stat have;
  if (!stat(file, &have)) return; /* not access(): the PS5 refuses it */
  core_random(r, sizeof r);
  ps5_snprintf(dir, sizeof dir, "%s/root/etc", root);
  mkdir(dir, 0777);
  for (int i = 0; i < 16; ++i) ps5_snprintf(text + 2 * i, 3, "%02x", r[i]);
  text[32] = '\n';
  int fd = open(file, O_WRONLY | O_CREAT | O_EXCL, 0644);
  if (fd < 0) return;
  if (write(fd, text, 33) != 33) core_log("could not write %s", file);
  close(fd);
}

/* Absolute path of the program, cleaned. 0, or -1 with errno. */
static int absolute(const char* guest, char out[1024]) {
  char joined[2048];
  if (!guest) { g_errno = LINUX_EFAULT; return -1; }
  if (!*guest) { g_errno = LINUX_ENOENT; return -1; }
  size_t n = ps5_strlen(guest), c = *guest == '/' ? 0 : ps5_strlen(cwd) + 1;
  if (n + c >= 1024 - 1) { g_errno = LINUX_ENAMETOOLONG; return -1; }
  if (c) { ps5_memcpy(joined, cwd, c - 1); joined[c - 1] = '/'; }
  ps5_memcpy(joined + c, guest, n + 1);
  clean(joined, out);
  return 0;
}
const char* files_host_path(const char* guest, char out[1024]) {
  char p[1024];
  if (absolute(guest, p)) return NULL;
  make_folders();
  if (below(p, root) || below(root, p) || !p[1]) {
    /* ".." has to fail when the folder before it does not exist: leave that to the console */
    if (*guest == '/' && ps5_strlen(guest) < 1024) return ps5_memcpy(out, guest, ps5_strlen(guest) + 1);
    if (ps5_strlen(cwd) + 1 + ps5_strlen(guest) < 1024) { ps5_snprintf(out, 1024, "%s/%s", cwd, guest); return out; }
    return ps5_memcpy(out, p, ps5_strlen(p) + 1);
  }
  if (!ps5_strcmp(p, "/proc/self/exe") && g_guest_path) { ps5_snprintf(out, 1024, "%s", g_guest_path); return out; }
  static const char* const tmp[] = {"/tmp", "/var/tmp", "/dev/shm"};
  int n = -1;
  for (int i = 0; i < 3; ++i) if (below(p, tmp[i])) n = ps5_snprintf(out, 1024, "%s/tmp%s", root, p + ps5_strlen(tmp[i]));
  if (n < 0) {
    n = ps5_snprintf(out, 1024, "%s/root%s", root, p);
    if (!ps5_strcmp(p, "/etc/machine-id")) make_machine_id(out);
    static const char own[] = "/app0/assets/ca-certificates.crt";
    struct stat have;
    if (!ps5_strcmp(p, "/etc/ssl/certs/ca-certificates.crt") && stat(out, &have) && !stat(own, &have)) ps5_snprintf(out, 1024, "%s", own);
    log_once(p, out);
  }
  if (n >= 1024) { g_errno = LINUX_ENAMETOOLONG; return NULL; }
  return out;
}

char* ps5_getcwd(char* buf, size_t n) {
  size_t need = ps5_strlen(cwd) + 1;
  if (buf ? n < need : n && n < need) { g_errno = buf && !n ? LINUX_EINVAL : LINUX_ERANGE; return NULL; }
  if (!buf && !(buf = ps5_malloc(n ? n : need))) return NULL;
  return ps5_memcpy(buf, cwd, need);
}

/* The console offers apps no way to make or read symbolic links, so this only
 * has to clean the path and check that every part of it exists. */
char* ps5_realpath(const char* restrict path, char* restrict out) {
  char done[1024] = "", next[1024];
  if (!path) { g_errno = LINUX_EINVAL; return NULL; }
  if (!*path) { g_errno = LINUX_ENOENT; return NULL; }
  const char* parts[2] = {*path == '/' ? "" : cwd, path};
  size_t n = 0;
  int folder = 1; /* the part before is one */
  for (int k = 0; k < 2; ++k) {
    for (const char* p = parts[k]; *p;) {
      if (*p == '/') { ++p; continue; }
      if (!folder) { g_errno = LINUX_ENOTDIR; return NULL; }
      size_t len = ps5_strcspn(p, "/");
      const char* name = p;
      p += len;
      if (len == 1 && *name == '.') continue;
      if (len == 2 && name[0] == '.' && name[1] == '.') { while (n && done[--n] != '/') {} done[n] = 0; continue; }
      if (n + len + 2 > sizeof done) { g_errno = LINUX_ENAMETOOLONG; return NULL; }
      done[n++] = '/';
      ps5_memcpy(done + n, name, len);
      done[n += len] = 0;
      if (below(root, done)) continue; /* parents of <root>: the console may hide them */
      struct linux_stat st;
      if (ps5___lxstat64(1, done, &st)) return NULL;
      folder = (st.st_mode & 0170000) == 0040000;
      if ((st.st_mode & 0170000) == 0120000) CORE_LOG_ONCE("realpath: %s is a symbolic link, not followed", done);
      if (!ps5_strcmp(done, "/proc/self/exe") && g_guest_path) { n = (size_t)ps5_snprintf(next, sizeof next, "%s", g_guest_path); ps5_memcpy(done, next, n + 1); }
    }
    if (path[ps5_strlen(path) - 1] == '/' && !folder) { g_errno = LINUX_ENOTDIR; return NULL; }
  }
  if (!n) { done[n++] = '/'; done[n] = 0; }
  if (!out && !(out = ps5_malloc(n + 1 > 4096 ? n + 1 : 4096))) return NULL;
  return ps5_memcpy(out, done, n + 1);
}
int64_t ps5_readlink(const char* restrict path, char* restrict buf, size_t n) {
  char p[1024];
  struct linux_stat st;
  if (absolute(path, p)) return -1;
  if (!ps5_strcmp(p, "/proc/self/exe") && g_guest_path) {
    size_t len = ps5_strlen(g_guest_path);
    if (len > n) len = n;
    ps5_memcpy(buf, g_guest_path, len);
    return (int64_t)len;
  }
  if (ps5___lxstat64(1, path, &st)) return -1;
  if ((st.st_mode & 0170000) == 0120000) CORE_LOG_ONCE("readlink: %.200s is a link that apps cannot read", p);
  g_errno = LINUX_EINVAL; /* not a link */
  return -1;
}
