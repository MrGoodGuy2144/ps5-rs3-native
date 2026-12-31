// SPDX-License-Identifier: GPL-3.0-or-later
/* Argument loggers. Each W() below stands in front of one import, notes what is
 * asked for and calls the real function. Never logged: environment values, file
 * contents, network contents. Results are read after the call; errno is kept by
 * trace_args(). */
#define _GNU_SOURCE
#include <dirent.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include "trace.h"

/* W(name, result, (params), (args)): declares real_name, then the wrapper body. */
#define W(n, R, P) static R(*real_##n) P; static R t_##n P
#define S(s) ((s) ? (s) : "(null)")
typedef unsigned int u32;
typedef void* ptr;
typedef const char* str;

/* ---- raw system calls and system facts ---- */
W(syscall, long, (long n, long a, long b, long c, long d, long e, long f)) {
  long r = real_syscall(n, a, b, c, d, e, f);
  if (n == 202) trace_args("syscall 202 futex op=%#lx", b); else trace_args("syscall %ld", n);
  return r;
}
W(sysconf, long, (int n)) { long r = real_sysconf(n); trace_args("sysconf %d -> %ld", n, r); return r; }
W(get_nprocs, int, (void)) { int r = real_get_nprocs(); trace_args("get_nprocs -> %d", r); return r; }
W(sysinfo, int, (ptr p)) { int r = real_sysinfo(p); trace_args("sysinfo -> %d", r); return r; }
W(getenv, char*, (str n)) { char* r = real_getenv(n); trace_args("getenv %s%s", n, r ? " (set)" : ""); return r; }
W(secure_getenv, char*, (str n)) { char* r = real_secure_getenv(n); trace_args("getenv %s%s (secure_getenv)", n, r ? " (set)" : ""); return r; }
W(getauxval, unsigned long, (unsigned long n)) { trace_args("getauxval %lu", n); return real_getauxval(n); }
W(kill, int, (int p, int s)) { int r = real_kill(p, s); trace_args("kill pid=%d sig=%d -> %d", p, s, r); return r; }
W(raise, int, (int s)) { trace_args("raise %d", s); return real_raise(s); }
W(clock_gettime, int, (int c, struct timespec* t)) {
  static u32 seen; /* very frequent: note each clock once */
  if (c < 0 || c > 31 || !(seen & 1u << c)) { trace_args("clock_gettime clock=%d", c); if (c >= 0 && c < 32) __atomic_fetch_or(&seen, 1u << c, __ATOMIC_RELAXED); }
  return real_clock_gettime(c, t);
}
W(nanosleep, int, (const struct timespec* a, struct timespec* b)) { trace_args_range(a->tv_sec * 1000000 + a->tv_nsec / 1000, "nanosleep us"); return real_nanosleep(a, b); }
W(usleep, int, (u32 us)) { trace_args_range(us, "usleep us"); return real_usleep(us); }
W(sleep, u32, (u32 s)) { trace_args("sleep %u", s); return real_sleep(s); }
W(dl_iterate_phdr, int, (ptr cb, ptr d)) { trace_args("dl_iterate_phdr"); return real_dl_iterate_phdr(cb, d); }

/* ---- memory: also checks that munmap frees whole mappings ---- */
#define MAPS 8192
static struct { uintptr_t a; size_t n; } maps[MAPS];
static pthread_mutex_t maps_lock = PTHREAD_MUTEX_INITIALIZER;
static void map_add(void* p, size_t n) {
  if (p == (void*)-1) return;
  pthread_mutex_lock(&maps_lock);
  int i = 0;
  while (i < MAPS && maps[i].n) ++i;
  if (i < MAPS) { maps[i].a = (uintptr_t)p; maps[i].n = n; } else trace_args("mmap table full");
  pthread_mutex_unlock(&maps_lock);
}
static str map_del(void* p, size_t n) {
  str r = "of unknown memory";
  uintptr_t a = (uintptr_t)p;
  n = (n + 4095) & ~4095ul;
  pthread_mutex_lock(&maps_lock);
  for (int i = 0; i < MAPS; ++i) if (maps[i].n && a >= maps[i].a && a < maps[i].a + maps[i].n) {
    uintptr_t s = maps[i].a, e = s + maps[i].n;
    if (a == s && a + n >= e) { r = a + n == e ? "whole" : "more than one mapping"; maps[i].n = 0; }
    else if (a == s) { r = "PARTIAL head"; maps[i].a = a + n; maps[i].n = e - (a + n); }
    else if (a + n >= e) { r = "PARTIAL tail"; maps[i].n = a - s; }
    else { r = "PARTIAL middle"; maps[i].n = a - s; }
    break;
  }
  pthread_mutex_unlock(&maps_lock);
  return r;
}
static ptr mapped(ptr r, ptr a, size_t n, int prot, int fl, int fd, long off) {
  trace_args_range((long long)n, "mmap prot=%d flags=%#x fd=%s hint=%s off%s0 len%%16K%s0 -> %s; size", prot, fl, fd < 0 ? "-1" : "file",
                   a ? "yes" : "no", off ? "!=" : "=", n % 16384 ? "!=" : "=", r == (ptr)-1 ? "FAILED" : "ok");
  map_add(r, (n + 4095) & ~4095ul);
  return r;
}
W(mmap64, ptr, (ptr a, size_t n, int prot, int fl, int fd, long off)) { return mapped(real_mmap64(a, n, prot, fl, fd, off), a, n, prot, fl, fd, off); }
W(mmap, ptr, (ptr a, size_t n, int prot, int fl, int fd, long off)) { return mapped(real_mmap(a, n, prot, fl, fd, off), a, n, prot, fl, fd, off); }
W(munmap, int, (ptr a, size_t n)) {
  str how = map_del(a, n);
  trace_args_range((long long)n, "munmap %s%s; size", how, (uintptr_t)a % 16384 ? " (address not 16K aligned)" : "");
  return real_munmap(a, n);
}
W(mremap, ptr, (ptr a, size_t o, size_t n, int fl, ptr na)) {
  ptr r = real_mremap(a, o, n, fl, na);
  trace_args_range((long long)n, "mremap flags=%d %s -> %s %s; new size", fl, n > o ? "grow" : "shrink", r == a ? "same address" : r == (ptr)-1 ? "FAILED" : "moved", o % 16384 ? "(old size not 16K multiple)" : "");
  if (r != (ptr)-1) { map_del(a, o); map_add(r, (n + 4095) & ~4095ul); }
  return r;
}
W(mprotect, int, (ptr a, size_t n, int prot)) { trace_args_range((long long)n, "mprotect prot=%d; size", prot); return real_mprotect(a, n, prot); }
W(madvise, int, (ptr a, size_t n, int v)) { trace_args_range((long long)n, "madvise %d; size", v); return real_madvise(a, n, v); }
W(memalign, ptr, (size_t al, size_t n)) { trace_args_range((long long)n, "memalign align=%zu; size", al); return real_memalign(al, n); }

/* ---- signals and threads ---- */
W(sigaction, int, (int s, const struct sigaction* a, struct sigaction* o)) {
  int r = real_sigaction(s, a, o);
  if (!a) trace_args("sigaction %d query", s);
  else trace_args("sigaction %d flags=%#x handler=%s", s, (u32)a->sa_flags, a->sa_handler == SIG_IGN ? "ignore" : a->sa_handler == SIG_DFL ? "default" : "function");
  return r;
}
W(sigaltstack, int, (const stack_t* a, stack_t* o)) {
  int r = real_sigaltstack(a, o);
  if (a) trace_args("sigaltstack flags=%d size=%zu -> %d", a->ss_flags, a->ss_size, r); else trace_args("sigaltstack query -> %d", r);
  return r;
}
W(pthread_attr_setstacksize, int, (pthread_attr_t* a, size_t n)) { int r = real_pthread_attr_setstacksize(a, n); trace_args("pthread_attr_setstacksize %zu -> %d", n, r); return r; }
W(pthread_attr_getstacksize, int, (const pthread_attr_t* a, size_t* n)) { int r = real_pthread_attr_getstacksize(a, n); trace_args("pthread_attr_getstacksize -> %zu", *n); return r; }
W(pthread_mutex_init, int, (pthread_mutex_t* m, const pthread_mutexattr_t* a)) { trace_args("pthread_mutex_init attr=%s", a ? "yes" : "NULL"); return real_pthread_mutex_init(m, a); }
W(pthread_setschedparam, int, (pthread_t t, int p, const struct sched_param* s)) { int r = real_pthread_setschedparam(t, p, s); trace_args("pthread_setschedparam policy=%d priority=%d -> %d", p, s->sched_priority, r); return r; }

/* ---- dynamic loading ---- */
W(dlopen, ptr, (str n, int f)) { ptr r = real_dlopen(n, f); trace_args("dlopen %s flags=%#x -> %s", S(n), f, r ? "ok" : "NULL"); return r; }
W(dlsym, ptr, (ptr h, str n)) { ptr r = real_dlsym(h, n); trace_args("dlsym %s%s -> %s", n, h == (ptr)-1 ? " (RTLD_NEXT)" : !h ? " (RTLD_DEFAULT)" : "", r ? "ok" : "NULL"); return r; }

/* ---- files ---- */
W(open64, int, (str p, int f, u32 m)) { int r = real_open64(p, f, m); trace_args("open %s flags=%#x%s", p, f, r < 0 ? " -> error" : ""); return r; }
W(__open64_2, int, (str p, int f)) { int r = real___open64_2(p, f); trace_args("open %s flags=%#x%s", p, f, r < 0 ? " -> error" : ""); return r; }
W(open, int, (str p, int f, u32 m)) { int r = real_open(p, f, m); trace_args("open %s flags=%#x%s", p, f, r < 0 ? " -> error" : ""); return r; }
W(fopen, FILE*, (str p, str m)) { FILE* r = real_fopen(p, m); trace_args("fopen %s mode=%s%s", p, m, r ? "" : " -> NULL"); return r; }
W(fopen64, FILE*, (str p, str m)) { FILE* r = real_fopen64(p, m); trace_args("fopen %s mode=%s%s", p, m, r ? "" : " -> NULL"); return r; }
#define PATH1(n) W(n, int, (str p)) { int r = real_##n(p); trace_args(#n " %s%s", p, r ? " -> error" : ""); return r; }
#define STAT(n, what) W(n, int, (int v, str p, ptr s)) { int r = real_##n(v, p, s); trace_args(what " ver=%d %s%s", v, p, r ? " -> error" : ""); return r; }
STAT(__xstat64, "stat") STAT(__xstat, "stat") STAT(__lxstat64, "lstat") STAT(__lxstat, "lstat")
PATH1(remove) PATH1(unlink) PATH1(rmdir)
W(mkdir, int, (str p, u32 m)) { int r = real_mkdir(p, m); trace_args("mkdir %s mode=%o%s", p, m, r ? " -> error" : ""); return r; }
W(mkfifo, int, (str p, u32 m)) { int r = real_mkfifo(p, m); trace_args("mkfifo %s%s", p, r ? " -> error" : ""); return r; }
W(access, int, (str p, int m)) { int r = real_access(p, m); trace_args("access %s mode=%d%s", p, m, r ? " -> error" : ""); return r; }
W(rename, int, (str a, str b)) { int r = real_rename(a, b); trace_args("rename %s to %s%s", a, b, r ? " -> error" : ""); return r; }
W(opendir, DIR*, (str p)) { DIR* r = real_opendir(p); trace_args("opendir %s%s", p, r ? "" : " -> NULL"); return r; }
W(readlink, ssize_t, (str p, char* b, size_t n)) { trace_args("readlink %s", p); return real_readlink(p, b, n); }
W(realpath, char*, (str p, char* o)) { char* r = real_realpath(p, o); trace_args("realpath %s%s", p, r ? "" : " -> NULL"); return r; }
W(mkstemp64, int, (char* p)) { trace_args("mkstemp %s", p); return real_mkstemp64(p); }
W(utimes, int, (str p, ptr t)) { trace_args("utimes %s", p); return real_utimes(p, t); }
W(fchmod, int, (int fd, u32 m)) { trace_args("fchmod %o", m); return real_fchmod(fd, m); }
W(fcntl64, int, (int fd, int c, long a)) {
  if (c >= 5 && c <= 7) { /* file locks (SQLite); Linux struct flock */
    const struct { short type, whence; long start, len; int pid; }* l = (const void*)a;
    short want = l->type;
    long start = l->start, len = l->len;
    int q = real_fcntl64(fd, c, a);
    trace_args("fcntl cmd=%d lock type=%d whence=%d start=%#lx len=%ld%s", c, want, l->whence, start, len, q < 0 ? " -> error" : "");
    return q;
  }
  int r = real_fcntl64(fd, c, a); trace_args(c == 1 || c == 3 ? "fcntl cmd=%d%s" : "fcntl cmd=%d%s arg=%#lx", c, r < 0 ? " -> error" : "", a); return r; }
W(ioctl, int, (int fd, unsigned long c, ptr a)) { int r = real_ioctl(fd, c, a); trace_args("ioctl %#lx%s", c, r < 0 ? " -> error" : ""); return r; }

/* ---- network: names, ports and options only ---- */
W(getaddrinfo, int, (str h, str s, const struct addrinfo* i, struct addrinfo** o)) {
  int r = real_getaddrinfo(h, s, i, o);
  trace_args("getaddrinfo %s service=%s family=%d socktype=%d flags=%#x -> %d", S(h), S(s), i ? i->ai_family : -1, i ? i->ai_socktype : -1, i ? (u32)i->ai_flags : 0u, r);
  return r;
}
static void note_addr(str what, const struct sockaddr* a) {
  if (a->sa_family == AF_INET || a->sa_family == AF_INET6) trace_args("%s family=%d port=%d", what, a->sa_family, ntohs(((const struct sockaddr_in*)a)->sin_port));
  else trace_args("%s family=%d", what, a->sa_family);
}
W(connect, int, (int fd, const struct sockaddr* a, socklen_t n)) { note_addr("connect", a); return real_connect(fd, a, n); }
W(bind, int, (int fd, const struct sockaddr* a, socklen_t n)) { note_addr("bind", a); return real_bind(fd, a, n); }
W(socket, int, (int f, int t, int p)) { int r = real_socket(f, t, p); trace_args("socket family=%d type=%#x protocol=%d%s", f, (u32)t, p, r < 0 ? " -> error" : ""); return r; }
W(setsockopt, int, (int fd, int l, int o, const int* v, socklen_t n)) { int r = real_setsockopt(fd, l, o, v, n); trace_args("setsockopt level=%d option=%d value=%d length=%u -> %d", l, o, v && n >= 4 ? *v : 0, n, r); return r; }
W(getsockopt, int, (int fd, int l, int o, ptr v, socklen_t* n)) { int r = real_getsockopt(fd, l, o, v, n); trace_args("getsockopt level=%d option=%d -> %d", l, o, r); return r; }
W(send, ssize_t, (int fd, const void* b, size_t n, int f)) { trace_args_range((long long)n, "send flags=%#x; bytes", (u32)f); return real_send(fd, b, n, f); }
W(recv, ssize_t, (int fd, ptr b, size_t n, int f)) { trace_args("recv flags=%#x", (u32)f); return real_recv(fd, b, n, f); }

/* ---- locale ---- */
W(setlocale, char*, (int c, str l)) { char* r = real_setlocale(c, l); trace_args("setlocale %d %s -> %s", c, l ? (*l ? l : "\"\"") : "query", S(r)); return r; }
W(__newlocale, ptr, (int m, str l, ptr b)) { ptr r = real___newlocale(m, l, b); trace_args("newlocale mask=%#x %s -> %s", (u32)m, *l ? l : "\"\"", r ? "ok" : "NULL"); return r; }
W(__nl_langinfo_l, char*, (int i, ptr l)) { char* r = real___nl_langinfo_l(i, l); trace_args("nl_langinfo_l %#x -> %s", (u32)i, S(r)); return r; }
W(iconv_open, ptr, (str t, str f)) { ptr r = real_iconv_open(t, f); trace_args("iconv_open %s from %s -> %s", t, f, r == (ptr)-1 ? "error" : "ok"); return r; }

/* ---- SDL: struct layouts are SDL2's public ABI ---- */
typedef struct { int freq; uint16_t format; uint8_t channels, silence; uint16_t samples, padding; u32 size; ptr callback, userdata; } audio_spec;
W(SDL_Init, int, (u32 f)) { int r = real_SDL_Init(f); trace_args("SDL_Init %#x -> %d", f, r); return r; }
W(SDL_InitSubSystem, int, (u32 f)) { int r = real_SDL_InitSubSystem(f); trace_args("SDL_InitSubSystem %#x -> %d", f, r); return r; }
W(SDL_QuitSubSystem, void, (u32 f)) { trace_args("SDL_QuitSubSystem %#x", f); real_SDL_QuitSubSystem(f); }
W(SDL_GL_SetAttribute, int, (int a, int v)) { int r = real_SDL_GL_SetAttribute(a, v); trace_args("SDL_GL_SetAttribute %d = %d -> %d", a, v, r); return r; }
W(SDL_CreateWindow, ptr, (str t, int x, int y, int w, int h, u32 f)) { ptr r = real_SDL_CreateWindow(t, x, y, w, h, f); trace_args("SDL_CreateWindow \"%s\" x=%#x y=%#x %dx%d flags=%#x -> %s", t, (u32)x, (u32)y, w, h, f, r ? "ok" : "NULL"); return r; }
W(SDL_SetWindowFullscreen, int, (ptr w, u32 f)) { trace_args("SDL_SetWindowFullscreen %#x", f); return real_SDL_SetWindowFullscreen(w, f); }
W(SDL_SetWindowMinimumSize, void, (ptr w, int a, int b)) { trace_args("SDL_SetWindowMinimumSize %dx%d", a, b); real_SDL_SetWindowMinimumSize(w, a, b); }
W(SDL_EventState, uint8_t, (u32 t, int s)) { uint8_t r = real_SDL_EventState(t, s); trace_args("SDL_EventState type=%#x state=%d -> %d", t, s, r); return r; }
W(SDL_JoystickEventState, int, (int s)) { int r = real_SDL_JoystickEventState(s); trace_args("SDL_JoystickEventState %d -> %d", s, r); return r; }
W(SDL_NumJoysticks, int, (void)) { int r = real_SDL_NumJoysticks(); trace_args("SDL_NumJoysticks -> %d", r); return r; }
W(SDL_GetNumVideoDisplays, int, (void)) { int r = real_SDL_GetNumVideoDisplays(); trace_args("SDL_GetNumVideoDisplays -> %d", r); return r; }
W(SDL_GetCurrentDisplayMode, int, (int i, int* m)) { int r = real_SDL_GetCurrentDisplayMode(i, m); trace_args("SDL_GetCurrentDisplayMode %d -> %d format=%#x %dx%d@%d", i, r, (u32)m[0], m[1], m[2], m[3]); return r; }
W(SDL_CreateSystemCursor, ptr, (int i)) { trace_args("SDL_CreateSystemCursor %d", i); return real_SDL_CreateSystemCursor(i); }
W(SDL_GetWindowWMInfo, int, (ptr w, u32* i)) {
  /* version (3 bytes), then the window system, then its handles */
  int r = real_SDL_GetWindowWMInfo(w, i);
  trace_args("SDL_GetWindowWMInfo version=%d.%d.%d -> %d subsystem=%u display=%s window=%s", i[0] & 255, i[0] >> 8 & 255, i[0] >> 16 & 255, r, i[1], *(ptr*)(i + 2) ? "set" : "NULL", *(ptr*)(i + 4) ? "set" : "0");
  return r;
}
W(SDL_OpenAudioDevice, u32, (str d, int c, const audio_spec* w, audio_spec* h, int ch)) {
  u32 r = real_SDL_OpenAudioDevice(d, c, w, h, ch);
  trace_args("SDL_OpenAudioDevice device=%s capture=%d want freq=%d format=%#x channels=%d samples=%d callback=%s changes=%#x -> %u", S(d), c, w->freq, w->format, w->channels, w->samples, w->callback ? "yes" : "no", (u32)ch, r);
  if (r && h) trace_args("SDL_OpenAudioDevice obtained freq=%d format=%#x channels=%d samples=%d size=%u", h->freq, h->format, h->channels, h->samples, h->size);
  return r;
}
W(SDL_PauseAudioDevice, void, (u32 d, int p)) { trace_args("SDL_PauseAudioDevice pause=%d", p); real_SDL_PauseAudioDevice(d, p); }

/* ---- EGL ---- */
static str attribs(const int* a, char* b, size_t n) {
  size_t k = 0;
  b[0] = 0;
  if (!a) return "NULL";
  for (int i = 0; i < 64 && a[i] != 0x3038 && k + 32 < n; i += 2) k += (size_t)snprintf(b + k, n - k, " %#x=%#x", (u32)a[i], (u32)a[i + 1]);
  return b;
}
#define ATTR(a) char b_[512]; str at = attribs(a, b_, sizeof b_)
W(eglGetDisplay, ptr, (ptr d)) { ptr r = real_eglGetDisplay(d); trace_args("eglGetDisplay native=%s -> %s", d ? "set" : "default", r ? "ok" : "NULL"); return r; }
W(eglInitialize, u32, (ptr d, int* a, int* b)) { u32 r = real_eglInitialize(d, a, b); trace_args("eglInitialize -> %u version %d.%d", r, a ? *a : -1, b ? *b : -1); return r; }
W(eglBindAPI, u32, (u32 a)) { u32 r = real_eglBindAPI(a); trace_args("eglBindAPI %#x -> %u", a, r); return r; }
W(eglQueryString, str, (ptr d, int n)) { str r = real_eglQueryString(d, n); trace_args("eglQueryString display=%s %#x -> %.300s", d ? "set" : "none", (u32)n, S(r)); return r; }
W(eglGetConfigs, u32, (ptr d, ptr c, int n, int* o)) { u32 r = real_eglGetConfigs(d, c, n, o); trace_args("eglGetConfigs max=%d -> %u found=%d", n, r, o ? *o : -1); return r; }
W(eglChooseConfig, u32, (ptr d, const int* a, ptr c, int n, int* o)) { u32 r = real_eglChooseConfig(d, a, c, n, o); ATTR(a); trace_args("eglChooseConfig%s max=%d -> %u found=%d", at, n, r, o ? *o : -1); return r; }
W(eglCreateContext, ptr, (ptr d, ptr c, ptr s, const int* a)) { ptr r = real_eglCreateContext(d, c, s, a); ATTR(a); trace_args("eglCreateContext%s share=%s config=%s -> %s", at, s ? "yes" : "no", c ? "set" : "none", r ? "ok" : "NULL"); return r; }
W(eglCreatePbufferSurface, ptr, (ptr d, ptr c, const int* a)) { ptr r = real_eglCreatePbufferSurface(d, c, a); ATTR(a); trace_args("eglCreatePbufferSurface%s -> %s", at, r ? "ok" : "NULL"); return r; }
W(eglCreateWindowSurface, ptr, (ptr d, ptr c, ptr w, const int* a)) { ptr r = real_eglCreateWindowSurface(d, c, w, a); ATTR(a); trace_args("eglCreateWindowSurface %s -> %s", at, r ? "ok" : "NULL"); return r; }
W(eglSwapInterval, u32, (ptr d, int i)) { u32 r = real_eglSwapInterval(d, i); trace_args("eglSwapInterval %d -> %u", i, r); return r; }
W(eglQuerySurface, u32, (ptr d, ptr s, int a, int* v)) { u32 r = real_eglQuerySurface(d, s, a, v); trace_args("eglQuerySurface %#x -> %u value=%d", (u32)a, r, r ? *v : 0); return r; }
W(eglMakeCurrent, u32, (ptr d, ptr a, ptr b, ptr c)) { u32 r = real_eglMakeCurrent(d, a, b, c); trace_args("eglMakeCurrent surface=%s context=%s -> %u", a ? "yes" : "none", c ? "yes" : "none", r); return r; }

/* ---- OpenGL. Functions handed out by eglGetProcAddress get a stub as well, so they are counted. ---- */
static str (*real_glGetStringi)(u32, u32);
static str t_glGetStringi(u32 n, u32 i) {
  str r = real_glGetStringi(n, i);
  trace_args("glGetStringi %#x", n);
  if (n == 0x1f03 && r) trace_args("driver has %s", r);
  return r;
}
static void (*real_glGetInternalformativ)(u32, u32, u32, int, int*);
static void t_glGetInternalformativ(u32 t, u32 f, u32 p, int n, int* v) { real_glGetInternalformativ(t, f, p, n, v); trace_args("glGetInternalformativ target=%#x format=%#x %#x -> %d", t, f, p, n > 0 ? *v : 0); }
W(eglGetProcAddress, ptr, (str n)) {
  static struct { char* name; ptr stub; } seen[1024];
  static int count;
  static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
  ptr r = real_eglGetProcAddress(n);
  trace_args("eglGetProcAddress %s -> %s", n, r ? "ok" : "NULL");
  if (!r) return r;
  if (!strcmp(n, "glGetStringi")) { real_glGetStringi = (str(*)(u32, u32))r; r = (ptr)t_glGetStringi; }
  if (!strcmp(n, "glGetInternalformativ")) { real_glGetInternalformativ = (void (*)(u32, u32, u32, int, int*))r; r = (ptr)t_glGetInternalformativ; }
  pthread_mutex_lock(&lock);
  int i = 0;
  while (i < count && strcmp(seen[i].name, n)) ++i;
  if (i == count && count < 1024) { seen[i].name = strdup(n); seen[i].stub = slot_new(seen[i].name, "GetProcAddress", r, K_PASS); ++count; }
  if (i < 1024) r = seen[i].stub;
  pthread_mutex_unlock(&lock);
  return r;
}
W(glGetString, str, (u32 n)) { str r = real_glGetString(n); trace_args("glGetString %#x -> %.200s", n, S(r)); return r; }
W(glGetIntegerv, void, (u32 n, int* v)) { real_glGetIntegerv(n, v); trace_args_range(*v, "glGetIntegerv %#x -> first value", n); }
W(glGetFloatv, void, (u32 n, float* v)) { real_glGetFloatv(n, v); trace_args("glGetFloatv %#x -> %g", n, (double)*v); }
W(glEnable, void, (u32 n)) { trace_args("glEnable %#x", n); real_glEnable(n); }
W(glDisable, void, (u32 n)) { trace_args("glDisable %#x", n); real_glDisable(n); }
W(glPixelStorei, void, (u32 n, int v)) { trace_args("glPixelStorei %#x = %d", n, v); real_glPixelStorei(n, v); }
W(glTexImage2D, void, (u32 t, int l, int f, int w, int h, int b, u32 fm, u32 ty, ptr d)) {
  trace_args_range(w > h ? w : h, "glTexImage2D target=%#x internal=%#x format=%#x type=%#x data=%s; largest side", t, (u32)f, fm, ty, d ? "yes" : "NULL");
  real_glTexImage2D(t, l, f, w, h, b, fm, ty, d);
}
/* Which extension names the program compares against. */
static void note_ext(str a, str b) {
  if (a && b && !strncmp(a, "GL_", 3) && !strcmp(a, b)) trace_args("GL extension found: %s", a);
  if (a && !strncmp(a, "GL_", 3) && strlen(a) < 80) trace_args("GL name compared: %s", a);
  if (b && !strncmp(b, "GL_", 3) && strlen(b) < 80) trace_args("GL name compared: %s", b);
}
W(strstr, char*, (str a, str b)) { note_ext(NULL, b); return real_strstr(a, b); }
W(strcmp, int, (str a, str b)) { if (*a == 'G' && *b == 'G') note_ext(a, b); return real_strcmp(a, b); }

#define ALL(X) \
  X(syscall) X(sysconf) X(get_nprocs) X(sysinfo) X(getenv) X(secure_getenv) X(getauxval) X(kill) X(raise) X(clock_gettime) X(nanosleep) X(usleep) X(sleep) X(dl_iterate_phdr) \
  X(mmap64) X(mmap) X(munmap) X(mremap) X(mprotect) X(madvise) X(memalign) \
  X(sigaction) X(sigaltstack) X(pthread_attr_setstacksize) X(pthread_attr_getstacksize) X(pthread_mutex_init) X(pthread_setschedparam) \
  X(dlopen) X(dlsym) X(open64) X(__open64_2) X(open) X(fopen) X(fopen64) X(__xstat64) X(__xstat) X(__lxstat64) X(__lxstat) \
  X(remove) X(unlink) X(rmdir) X(mkdir) X(mkfifo) X(access) X(rename) X(opendir) X(readlink) X(realpath) X(mkstemp64) X(utimes) X(fchmod) \
  X(fcntl64) X(ioctl) X(getaddrinfo) X(connect) X(bind) X(socket) X(setsockopt) X(getsockopt) X(send) X(recv) \
  X(setlocale) X(__newlocale) X(__nl_langinfo_l) X(iconv_open) \
  X(SDL_Init) X(SDL_InitSubSystem) X(SDL_QuitSubSystem) X(SDL_GL_SetAttribute) X(SDL_CreateWindow) X(SDL_SetWindowFullscreen) X(SDL_SetWindowMinimumSize) \
  X(SDL_EventState) X(SDL_JoystickEventState) X(SDL_NumJoysticks) X(SDL_GetNumVideoDisplays) X(SDL_GetCurrentDisplayMode) X(SDL_CreateSystemCursor) \
  X(SDL_GetWindowWMInfo) X(SDL_OpenAudioDevice) X(SDL_PauseAudioDevice) \
  X(eglGetDisplay) X(eglInitialize) X(eglBindAPI) X(eglQueryString) X(eglGetConfigs) X(eglChooseConfig) X(eglCreateContext) X(eglCreatePbufferSurface) \
  X(eglCreateWindowSurface) X(eglSwapInterval) X(eglQuerySurface) X(eglMakeCurrent) X(eglGetProcAddress) \
  X(glGetString) X(glGetIntegerv) X(glGetFloatv) X(glEnable) X(glDisable) X(glPixelStorei) X(glTexImage2D) X(strstr) X(strcmp)

void* trace_wrap(const char* name, void* real) {
  if (!real) return real;
#define X(n) if (!strcmp(name, #n)) { memcpy(&real_##n, &real, sizeof real); return (void*)t_##n; }
  ALL(X)
#undef X
  return real;
}
