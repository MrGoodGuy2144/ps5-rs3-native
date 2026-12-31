#include <cstdio>
#include <cstdlib>
struct S { const char* n; S(const char* n) : n(n) { printf("ctor %s\n", n); } ~S() { printf("dtor %s\n", n); } };
static S a("a"), b("b");
__attribute__((constructor(101))) static void early(int c, char** v, char** e) { printf("early argc=%d argv1=%s env=%d\n", c, v[1], e && e[0]); }
__attribute__((destructor)) static void late() { printf("destructor function\n"); }
static void h1() { printf("atexit 1\n"); }
static void h2() { printf("atexit 2\n"); }
struct T { ~T() { printf("thread_local dtor\n"); } int x; };
static thread_local T tl;
int main(int c, char** v) { tl.x = 1; static S l("local"); atexit(h1); atexit(h2); printf("main %d %s %s\n", c, v[1], v[2]); return 0; }
