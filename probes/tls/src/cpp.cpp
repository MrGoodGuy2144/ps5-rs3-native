// What C++ code in the app does with threads: a thread_local with a destructor, a guarded static.
// SPDX-License-Identifier: GPL-3.0-or-later
extern "C" int cpp_destroyed;
int cpp_destroyed;

namespace
{
struct Counter
{
    int value = 100;
    ~Counter() { __atomic_fetch_add(&cpp_destroyed, 1, __ATOMIC_SEQ_CST); }
};
thread_local Counter counter;
int start_value(int value) { return value; }
} // namespace

extern "C" int cpp_touch(int value)
{
    static int first = start_value(value); // __cxa_guard_acquire
    counter.value += value;
    return counter.value - first + first;
}

#ifndef __linux__
// Two things the C++ library calls and the console's libraries do not have.
#include <pthread.h>
#include <stdlib.h>

extern "C" [[noreturn]] void __assert(const char *, const char *, int, const char *) { __builtin_trap(); }

namespace
{
struct AtExit { void (*run)(void *); void *object; AtExit *next; };
pthread_key_t exits;
pthread_once_t exits_once = PTHREAD_ONCE_INIT;
void run_exits(void *list)
{
    for (auto *e = static_cast<AtExit *>(list); e;)
    {
        AtExit *next = e->next;
        e->run(e->object);
        free(e);
        e = next;
    }
}
void make_key() { (void)pthread_key_create(&exits, run_exits); }
} // namespace

extern "C" int __cxa_thread_atexit_impl(void (*run)(void *), void *object, void *)
{
    pthread_once(&exits_once, make_key);
    auto *e = static_cast<AtExit *>(malloc(sizeof(AtExit)));
    if (!e) return -1;
    *e = {run, object, static_cast<AtExit *>(pthread_getspecific(exits))};
    return pthread_setspecific(exits, e);
}
#endif
