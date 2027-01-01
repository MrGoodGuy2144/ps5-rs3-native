/* Addresses of thread variables: taken, passed on and used from shared code,
 * from callbacks and from destructors, in many threads at once. */
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <mutex>
#include <thread>
#include <vector>
#define NI __attribute__((noinline))
static thread_local int a[16]; static thread_local long b; static thread_local char filler[0xc000];
struct Obj { int id = 0; std::vector<int> v; ~Obj(); }; static thread_local Obj obj; static std::atomic<int> destroyed{0}, bad{0};
Obj::~Obj() { if ((int)v.size() != id % 7 + 1) bad++; destroyed++; }
NI int* pa(int i) { return &a[i]; }
NI long* pb() { return &b; }
NI Obj* po() { return &obj; }
NI void add(int* p, int n) { *p += n; }
#ifdef CONSOLE /* apps may not use rdfsbase there; the client does not */
NI uintptr_t base() { uintptr_t x; __asm__("mov %%fs:0, %0" : "=r"(x)); return x; }
#else
NI uintptr_t base() { uintptr_t x; __asm__("rdfsbase %0" : "=r"(x)); return x; }
#endif
static thread_local int order; static int cmp(const void* x, const void* y) { order++; return *(int*)x - *(int*)y; }
int main() {
  std::set<void*> seen; std::mutex m; std::vector<std::thread> t;
  for (int id = 0; id < 48; id++) t.emplace_back([&, id] {
    if (a[3] || b || order) bad++;
    for (int k = 0; k < 2000; k++) { add(pa(k & 15), id); add(&a[k & 15], 1); *pb() += id; }
    long s = 0; for (int x : a) s += x; if (s != 2000L * (id + 1) || b != 2000L * id) bad++;
    uintptr_t f = base(); if ((uintptr_t)pa(0) >= f || (uintptr_t)pa(0) < f - 0xfca0 || (uintptr_t)pb() >= f) bad++;
    po()->id = id; for (int k = 0; k <= id % 7; k++) po()->v.push_back(k);
    int q[50]; for (int k = 0; k < 50; k++) q[k] = (k * 37) % 50; qsort(q, 50, 4, cmp); if (order < 49 || q[49] != 49) bad++;
    filler[id * 100] = 1; { std::lock_guard<std::mutex> l(m); seen.insert(pb()); }
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
  });
  for (auto& x : t) x.join();
  printf("bad %d destroyed %d distinct %zu main %ld\n", bad.load(), destroyed.load(), seen.size(), b); return bad != 0;
}
