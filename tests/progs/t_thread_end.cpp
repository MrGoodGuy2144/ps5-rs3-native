// What happens when a thread ends: thread_local objects first (newest first), then pthread keys.
#include <pthread.h>
#include <string>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include "../check.h"
static std::string order;
static pthread_key_t key;
static void key_gone(void*) { order += 'k'; }
struct mark { char c; explicit mark(char x) : c(x) {} ~mark() { order += c; } };
static thread_local mark a('a'), b('b');
static void use() { order += a.c; order += b.c; pthread_setspecific(key, &key); order += '|'; }
int main() {
  pthread_key_create(&key, key_gone);
  std::thread(use).join();
  CHECK("order at the end of a thread", order == "ab|bak");
  order.clear();
  pthread_t t;
  void* r = nullptr;
  pthread_create(&t, nullptr, [](void*) -> void* { use(); pthread_exit((void*)5); }, nullptr);
  CHECK("pthread_exit", !pthread_join(t, &r) && r == (void*)5);
  CHECK("order with pthread_exit", order == "ab|bak");
  std::mutex m;
  std::condition_variable c;
  std::unique_lock<std::mutex> l(m);
  auto from = std::chrono::steady_clock::now();
  CHECK("condition_variable times out", c.wait_for(l, std::chrono::milliseconds(30)) == std::cv_status::timeout && std::chrono::steady_clock::now() - from >= std::chrono::milliseconds(29));
  return CHECK_END();
}
