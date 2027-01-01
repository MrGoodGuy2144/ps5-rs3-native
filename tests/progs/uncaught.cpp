/* Errors that nobody catches must reach std::terminate, and a backtrace must end, also
 * through functions of the C library that call back. On the PS5 our code cannot be read. */
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <pthread.h>
#include <stdexcept>
#include <unwind.h>
static int frames;
static _Unwind_Reason_Code step(struct _Unwind_Context*, void*) { ++frames; return _URC_NO_REASON; }
static int compare(const void* a, const void* b) { if (!frames) _Unwind_Backtrace(step, nullptr); return *(const int*)a - *(const int*)b; }
static void last() {
  try { throw; } catch (const std::exception& e) { printf("terminate: %s\n", e.what()); }
  fflush(stdout);
  exit(0);
}
static void* thread(void*) { int v[2] = {2, 1}; qsort(v, 2, sizeof *v, compare); printf("sorted %d %d, backtrace %s\n", v[0], v[1], frames > 2 ? "ok" : "short"); fflush(stdout); throw std::runtime_error("in a thread"); }
int main() {
  std::set_terminate(last);
  pthread_t t;
  pthread_create(&t, nullptr, thread, nullptr);
  pthread_join(t, nullptr);
}
