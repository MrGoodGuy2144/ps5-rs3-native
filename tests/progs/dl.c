/* dlopen/dlsym/dladdr, own exports, the RTLD_NEXT pthread_create wrapper that rs2client uses, refused processes */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static int wrapped, seen;
typedef int (*pc)(pthread_t*, const pthread_attr_t*, void* (*)(void*), void*);
__attribute__((visibility("default"))) int pthread_create(pthread_t* t, const pthread_attr_t* a, void* (*f)(void*), void* p) { static pc real; if (!real) real = (pc)dlsym(RTLD_NEXT, "pthread_create"); wrapped++; return real(t, a, f, p); }
static void* th(void* p) { return p; }
static int cb(struct dl_phdr_info* i, size_t n, void* d) { for (int k = 0; k < i->dlpi_phnum; k++) { const ElfW(Phdr)* p = &i->dlpi_phdr[k]; uintptr_t s = i->dlpi_addr + p->p_vaddr; if (p->p_type == PT_LOAD && (uintptr_t)cb >= s && (uintptr_t)cb < s + p->p_memsz) seen++; } return 0; }
int main(void) { pthread_t t; void* v; pthread_create(&t, 0, th, (void*)9); pthread_join(t, &v); printf("wrapped %d ret %ld\n", wrapped, (long)v);
  void* m = dlopen("libm.so.6", RTLD_NOW); double (*c)(double) = dlsym(m, "cos"); printf("cos %.3f\n", c(0.5)); printf("null %d\n", dlsym(m, "no_such_function") == 0 && dlerror() != 0); dlclose(m);
  printf("missing lib %d\n", dlopen("libnotthere.so.9", RTLD_NOW) == 0 && dlerror() != 0);
  void* self = dlopen(0, RTLD_NOW); printf("self %d\n", dlsym(self, "pthread_create") == (void*)pthread_create);
  Dl_info d; int ok = dladdr((void*)pthread_create, &d); printf("dladdr %d %s\n", ok, d.dli_sname); dl_iterate_phdr(cb, 0); printf("phdr %d\n", seen);
  char e[300]; ssize_t n = readlink("/proc/self/exe", e, 299); e[n > 0 ? n : 0] = 0; printf("exe %s\n", strrchr(e, '/')); return 0; }
