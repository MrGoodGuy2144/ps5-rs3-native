#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
struct D { const char* n; ~D() { printf("~%s ", n); } };
static int deep(int n) { D d{"d"}; if (!n) throw std::runtime_error("deep"); return deep(n - 1) + 1; }
static int cmp(const void*, const void*) { throw 42; }
int main() {
  try { deep(5); } catch (const std::exception& e) { printf("caught %s\n", e.what()); }
  try { try { throw std::string("x"); } catch (...) { throw; } } catch (std::string& s) { printf("rethrow %s\n", s.c_str()); }
  int v[3] = {3, 1, 2};
  try { qsort(v, 3, sizeof *v, cmp); } catch (int i) { printf("through qsort %d\n", i); }
  std::vector<int> r(8);
  std::vector<std::thread> t;
  for (int i = 0; i < 8; i++) t.emplace_back([i, &r] { for (int k = 0; k < 200; k++) try { if (k >= 0) throw k; } catch (int x) { r[i] += x; } });
  for (auto& x : t) x.join();
  for (int x : r) printf("%d ", x); puts("");
}
