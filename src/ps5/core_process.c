// SPDX-License-Identifier: GPL-3.0-or-later
/* Environment, system information, and everything about other processes, which do
 * not exist here: those calls fail honestly and are logged once per kind. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/param.h>
#include <sys/cpuset.h>
#include "core_internal.h"
#include "linux_core.h"
#include "sce.h"

int* ps5___errno_location(void) { return &guest_self()->guest_errno; }

/* ---- environment ---- */
extern char* g_env[]; /* main.c */
const char* core_getenv(const char* name) {
  size_t n = strlen(name);
  for (int i = 0; g_env[i]; ++i) if (!strncmp(g_env[i], name, n) && g_env[i][n] == '=') return g_env[i] + n + 1;
  return NULL;
}
char* ps5_getenv(const char* name) { return (char*)core_getenv(name); }
char* ps5_secure_getenv(const char* name) { return (char*)core_getenv(name); }

/* ---- system information ---- */
int core_cpu_count(void) {
  static int count;
  if (!count) {
    cpuset_t set;
    CPU_ZERO(&set);
    int n = 0;
    if (!cpuset_getaffinity(CPU_LEVEL_WHICH, CPU_WHICH_PID, -1, sizeof set, &set)) for (int i = 0; i < CPU_SETSIZE; ++i) n += !!CPU_ISSET(i, &set);
    core_log("processor threads for this app: %d%s", n ? n : 8, n ? "" : " (assumed; the system did not say)");
    count = n ? n : 8;
  }
  return count;
}
static size_t memory_free(void) {
  size_t largest = 0;
  int64_t at = 0;
  if (sceKernelAvailableDirectMemorySize(0, sceKernelGetDirectMemorySize(), 0x10000, &at, &largest)) return 0;
  return largest; /* the largest free piece; the app's memory is hardly split */
}
int ps5_get_nprocs(void) { return core_cpu_count(); }
long ps5_sysconf(int what) {
  switch (what) {
    case LINUX_SC_PAGESIZE: return 16384;
    case LINUX_SC_CLK_TCK: return 100;
    case LINUX_SC_OPEN_MAX: return 1024;
    case LINUX_SC_GETPW_R_SIZE_MAX: return 1024;
    case LINUX_SC_NPROCESSORS_CONF: case LINUX_SC_NPROCESSORS_ONLN: return core_cpu_count();
    case LINUX_SC_PHYS_PAGES: return (long)(sceKernelGetDirectMemorySize() / 16384);
    case LINUX_SC_AVPHYS_PAGES: return (long)(memory_free() / 16384);
  }
  core_log("sysconf(%d) is unknown here", what);
  guest_set_errno(LINUX_EINVAL);
  return -1;
}
int ps5_sysinfo(struct linux_sysinfo* s) {
  struct timespec t;
  memset(s, 0, sizeof *s);
  clock_gettime(CLOCK_MONOTONIC, &t);
  s->uptime = t.tv_sec;
  s->totalram = (uint64_t)sceKernelGetDirectMemorySize();
  s->freeram = memory_free();
  s->procs = 1;
  s->mem_unit = 1;
  return 0;
}
int ps5_uname(struct linux_utsname* u) {
  memset(u, 0, sizeof *u);
  strcpy(u->sysname, "Linux");
  strcpy(u->nodename, "ps5");
  strcpy(u->release, "5.15.0");
  strcpy(u->version, "#1 SMP");
  strcpy(u->machine, "x86_64");
  strcpy(u->domainname, "(none)");
  return 0;
}
unsigned long ps5_getauxval(unsigned long type) {
  if (type == 6) return 16384; /* AT_PAGESZ */
  if (type == 23) return 0;    /* AT_SECURE */
  guest_set_errno(LINUX_ENOENT);
  return 0;
}
int ps5_getentropy(void* buf, size_t n) {
  if (n > 256) { guest_set_errno(LINUX_EIO); return -1; }
  core_random(buf, n);
  return 0;
}
linux_uid_t ps5_geteuid(void) { return 1000; }
int ps5_getpwuid_r(linux_uid_t uid, struct linux_passwd* pw, char* buf, size_t n, struct linux_passwd** result) {
  *result = NULL;
  if (uid != 1000) return 0; /* no such user is not an error */
  const char* home = core_getenv("HOME");
  int k = snprintf(buf, n, "player%c%c%s", 0, 0, home ? home : "/");
  if (k < 0 || (size_t)k >= n) return LINUX_ERANGE;
  memset(pw, 0, sizeof *pw);
  pw->pw_name = buf;
  pw->pw_passwd = pw->pw_gecos = pw->pw_shell = buf + 6; /* empty */
  pw->pw_uid = pw->pw_gid = 1000;
  pw->pw_dir = buf + 8;
  *result = pw;
  return 0;
}

/* ---- not available here ---- */
#define REFUSE(what, value, error) do { CORE_LOG_ONCE("refused %s", what); guest_set_errno(error); return value; } while (0)
int ps5_fork(void) { REFUSE("fork", -1, LINUX_ENOSYS); }
int ps5_execvp(const char* f, char* const a[]) { (void)f; (void)a; REFUSE("execvp", -1, LINUX_ENOSYS); }
void* ps5_popen(const char* c, const char* m) { (void)c; (void)m; REFUSE("popen", NULL, LINUX_ENOSYS); }
int ps5_pclose(void* f) { (void)f; REFUSE("pclose", -1, LINUX_ECHILD); }
int ps5_system(const char* c) { if (!c) return 0; REFUSE("system", -1, LINUX_ENOSYS); }
int ps5_waitpid(int pid, int* status, int options) { (void)pid; (void)status; (void)options; REFUSE("waitpid", -1, LINUX_ECHILD); }
int ps5_shmget(int key, size_t n, int flags) { (void)key; (void)n; (void)flags; REFUSE("shmget", -1, LINUX_ENOSYS); }
void* ps5_shmat(int id, const void* at, int flags) { (void)id; (void)at; (void)flags; REFUSE("shmat", (void*)-1, LINUX_EINVAL); }
int ps5_shmdt(const void* at) { (void)at; REFUSE("shmdt", -1, LINUX_EINVAL); }
int ps5_getcontext(void* c) { (void)c; REFUSE("getcontext", -1, LINUX_ENOSYS); }
int ps5_setcontext(const void* c) { (void)c; REFUSE("setcontext", -1, LINUX_ENOSYS); }
void ps5_makecontext(void) { core_die("makecontext was called although getcontext always fails"); }
int ps5_tcgetattr(int fd, void* t) { (void)fd; (void)t; guest_set_errno(LINUX_ENOTTY); return -1; } /* no terminal */
int ps5_tcsetattr(int fd, int a, const void* t) { (void)fd; (void)a; (void)t; guest_set_errno(LINUX_ENOTTY); return -1; }
/* There is no system log; only that something was written is noted, not what. */
void ps5_openlog(const char* id, int option, int facility) { (void)id; (void)option; (void)facility; }
void ps5_syslog(int priority, const char* fmt, ...) { (void)fmt; CORE_LOG_ONCE("syslog message of priority %d dropped", priority & 7); }
void ps5_closelog(void) {}
void ps5___syslog_chk(int priority, int flag, const char* fmt, ...) { (void)flag; (void)fmt; CORE_LOG_ONCE("syslog message of priority %d dropped", priority & 7); }
