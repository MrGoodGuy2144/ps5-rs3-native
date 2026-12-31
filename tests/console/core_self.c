// SPDX-License-Identifier: GPL-3.0-or-later
/* A Linux program that uses only functions of the core area, so that it runs on
 * the console before the other areas are ready. It cannot print: exit(0) means
 * everything was right, any other number is the line of the first failed check. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <link.h>
#include <malloc.h>
#include <pwd.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>

unsigned long crc32(unsigned long, const unsigned char*, unsigned);
int compress(unsigned char*, unsigned long*, const unsigned char*, unsigned long);
int uncompress(unsigned char*, unsigned long*, const unsigned char*, unsigned long);
extern int __cxa_thread_atexit_impl(void (*)(void*), void*, void*);
extern void* __dso_handle;

#define NEED(c) do { if (!(c)) exit(__LINE__); } while (0)
/* As large as the client's thread variables, which the PC loader expects exactly. */
static __thread struct { uint64_t words[600]; int number; char rest[0xfca0 - 4804]; } tv __attribute__((aligned(16)));
#define tls_words tv.words
#define tls_int tv.number
static int order, ctor_ran;
static volatile int sink;

__attribute__((constructor)) static void ctor(void) { ctor_ran = 1; }
__attribute__((noinline)) int exported_function(int x) { return x * 3; }
static int same(const char* a, const char* b) { while (*a && *a == *b) ++a, ++b; return *a == *b; }

static void tls(void) {
  uint64_t tp, canary;
  __asm__("movq %%fs:0, %0" : "=r"(tp));
  __asm__("movq %%fs:0x28, %0" : "=r"(canary));
  (void)canary;
  NEED(*(uint64_t*)tp == tp);
  for (int i = 0; i < 600; ++i) { NEED(!tls_words[i]); tls_words[i] = (uint64_t)i; }
  NEED(!tls_int && !((uintptr_t)tls_words & 15) && (uintptr_t)tls_words < tp && tp - (uintptr_t)tls_words == 0xfca0);
}

static void heap(void) {
  static char* p[400];
  unsigned s = 7;
  for (int round = 0; round < 20; ++round)
    for (int i = 0; i < 400; ++i) {
      s = s * 1103515245 + 12345;
      size_t n = 16 + (s >> 8) % (i % 10 ? 3000 : 200000);
      if (p[i]) { NEED(p[i][0] == (char)i); free(p[i]); }
      p[i] = i & 1 ? malloc(n) : calloc(1, n);
      NEED(p[i] && !((uintptr_t)p[i] & 15) && malloc_usable_size(p[i]) >= n);
      if (!(i & 1)) for (size_t k = 0; k < n; k += 97) NEED(!p[i][k]);
      for (size_t k = 0; k < n; k += 512) p[i][k] = (char)i;
      p[i][n - 1] = 1;
      p[i][0] = (char)i;
    }
  for (int i = 0; i < 400; ++i) free(p[i]);
  /* 1.2 GB alive, then the loading pattern of the game */
  static char* big[600];
  for (int i = 0; i < 600; ++i) { big[i] = malloc((2u << 20) + 64); NEED(big[i]); for (size_t k = 0; k < 2u << 20; k += 4096) big[i][k] = (char)i; }
  for (int i = 0; i < 600; ++i) for (size_t k = 0; k < 2u << 20; k += 65536) NEED(big[i][k] == (char)i);
  for (int i = 0; i < 20000; ++i) { int k = i * 7 % 600; free(big[k]); big[k] = malloc((2u << 20) + 64); NEED(big[k]); big[k][0] = 1; }
  for (int i = 0; i < 600; ++i) free(big[i]);
  char* r = malloc(10);
  for (int i = 0; i < 10; ++i) r[i] = (char)i;
  r = realloc(r, 30u << 20);
  for (int i = 0; i < 10; ++i) NEED(r[i] == i);
  free(r);
  char* a = memalign(16384, 100000);
  NEED(a && !((uintptr_t)a & 16383));
  free(a);
  errno = 0;
  NEED(!malloc((size_t)1 << 60) && errno == ENOMEM);
}

static void maps(void) {
  long page = sysconf(_SC_PAGESIZE);
  NEED(page == 16384 || page == 4096);
  unsigned char* c = mmap(NULL, 65536, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  NEED(c != MAP_FAILED && !c[0] && !c[65535]);
  static const unsigned char code[] = {0xb8, 42, 0, 0, 0, 0xc3}; /* mov $42,%eax; ret */
  for (unsigned i = 0; i < sizeof code; ++i) c[i] = code[i];
  NEED(!mprotect(c, 16384, PROT_READ | PROT_EXEC));
  NEED(((int (*)(void))c)() == 42);
  NEED(!munmap(c, 65536));
  c = mmap(NULL, 100u << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  NEED(c != MAP_FAILED);
  for (size_t i = 0; i < 100u << 20; i += 4096) NEED(!c[i]);
  c = mremap(c, 100u << 20, 1u << 20, MREMAP_MAYMOVE);
  NEED(c != MAP_FAILED && !munmap(c, 1u << 20));
}

static jmp_buf jb;
__attribute__((noinline)) static void jump(int n) { volatile char pad[64]; pad[0] = 0; if (n) jump(n - 1); else _longjmp(jb, 5); sink = pad[0]; }
static int seen;
static int on_image(struct dl_phdr_info* i, size_t n, void* d) { (void)d; if (n >= 24 && i->dlpi_phnum) ++seen; return 0; }

static void loading(void) {
  volatile int again = 0;
  int r = setjmp(jb);
  if (!again) { NEED(r == 0); again = 1; jump(10); }
  NEED(r == 5);
  int (*f)(int) = (int (*)(int))dlsym(RTLD_DEFAULT, "exported_function");
  NEED(f == exported_function && f(5) == 15);
  Dl_info d;
  NEED(dladdr((void*)exported_function, &d) && d.dli_sname && same(d.dli_sname, "exported_function"));
  NEED(!dlopen("libnothing_like_this.so", RTLD_NOW) && dlerror() && !dlerror());
  dl_iterate_phdr(on_image, NULL);
  NEED(seen >= 1);
}

static void process(void) {
  struct sysinfo si;
  struct utsname u;
  unsigned char e[64];
  int n = 0;
  NEED(getenv("HOME") && !getenv("RS3N_NOT_SET_ANYWHERE"));
  NEED(!sysinfo(&si) && si.totalram > 1u << 30 && si.freeram && si.mem_unit);
  NEED(get_nprocs() >= 1 && get_nprocs() <= 256);
  NEED(!uname(&u) && same(u.sysname, "Linux") && same(u.machine, "x86_64"));
  NEED(!getentropy(e, sizeof e));
  for (int i = 0; i < 64; ++i) n += !e[i];
  NEED(n < 10 && getpid() > 0);
  struct passwd pw, *res;
  static char buf[4096];
  NEED(!getpwuid_r(geteuid(), &pw, buf, sizeof buf, &res) && res == &pw && pw.pw_dir[0] == '/');
}

static void zip(void) {
  static unsigned char in[100000], z[110000], out[100000];
  unsigned long nz = sizeof z, no = sizeof out;
  for (int i = 0; i < 100000; ++i) in[i] = (unsigned char)(i * i >> 7);
  NEED(!compress(z, &nz, in, sizeof in) && nz < sizeof in && !uncompress(out, &no, z, nz) && no == sizeof in);
  for (int i = 0; i < 100000; ++i) NEED(in[i] == out[i]);
  NEED(crc32(0, (const unsigned char*)"123456789", 9) == 0xcbf43926);
}

/* Handlers run in the opposite order; a wrong order ends with a crash on purpose. */
static void last(void) { if (order != 2) __builtin_trap(); }
static void middle(void) { if (order != 1) __builtin_trap(); order = 2; }
static void of_thread(void* p) { if (p != &order || order) __builtin_trap(); order = 1; }

int main(int argc, char** argv) {
  NEED(ctor_ran && argc >= 1 && argv[0] && !argv[argc]);
  tls();
  heap();
  maps();
  loading();
  process();
  zip();
  atexit(last);
  atexit(middle);
  __cxa_thread_atexit_impl(of_thread, &order, &__dso_handle);
  return 0;
}
