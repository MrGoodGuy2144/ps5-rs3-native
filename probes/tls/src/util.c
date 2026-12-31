// Small helpers: %fs base, reading memory that may not be mapped, catching faults.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __linux__
#include <asm/prctl.h>
#include <dlfcn.h>
#include <sys/syscall.h>
#else
#include <machine/sysarch.h>
#endif

uint64_t fs_base(void)
{
    uint64_t base = 0;
#ifdef __linux__
    return syscall(SYS_arch_prctl, ARCH_GET_FS, &base) ? 0 : base;
#else
    return sysarch(AMD64_GET_FSBASE, &base) ? 0 : base;
#endif
}

int set_fs_base(uint64_t base)
{
#ifdef __linux__
    return (int)syscall(SYS_arch_prctl, ARCH_SET_FS, base);
#else
    return sysarch(AMD64_SET_FSBASE, &base);
#endif
}

// The kernel copies the bytes into a pipe, and refuses with EFAULT where nothing is mapped.
int safe_read(const void *address, void *data, size_t size)
{
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static int ends[2] = {-1, -1};
    int good = 0;
    if (size > 512) return -1;
    pthread_mutex_lock(&lock);
    if (ends[0] < 0 && pipe(ends) != 0)
    {
        ends[0] = -1;
        pthread_mutex_unlock(&lock);
        out("INFO no pipe (errno %d): reading %p directly", errno, address);
        memcpy(data, address, size);
        return 0;
    }
    const ssize_t n = write(ends[1], address, size);
    if (n > 0) good = read(ends[0], data, (size_t)n) == n && (size_t)n == size;
    pthread_mutex_unlock(&lock);
    return good ? 0 : -1;
}

int is_mapped(const void *address, size_t size)
{
    char byte;
    for (size_t at = 0; at < size; at += 0x1000)
        if (safe_read((const char *)address + at, &byte, 1)) return 0;
    return safe_read((const char *)address + size - 1, &byte, 1) == 0;
}

size_t mapped_after(const char *address, size_t limit)
{
    char byte;
    size_t size = 0;
    while (size < limit && safe_read(address + size, &byte, 1) == 0) size += 0x1000 - (size_t)((uintptr_t)(address + size) & 0xfff);
    return size < limit ? size : limit;
}

volatile int fault_signal;
void *volatile fault_address;
static pthread_t main_thread;

static void on_fault(int number, siginfo_t *info, void *context)
{
    fault_signal = number;
    fault_address = info ? info->si_addr : NULL;
    if (guard_stack && pthread_equal(pthread_self(), main_thread)) guard_recover();
    #ifdef __linux__
    void *at = (void *)((ucontext_t *)context)->uc_mcontext.gregs[REG_RIP];
#else
    void *at = context ? ((void **)context)[28] : NULL; // measured on another console, on 12.09
#endif
    out("CRASH signal %d, address %p, instruction %p, main thread %d; tls_block is at %p", number, fault_address, at,
        pthread_equal(pthread_self(), main_thread) != 0, (void *)(uintptr_t)tls_block);
    signal(number, SIG_DFL);
    raise(number);
}

void catch_faults(void)
{
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_sigaction = on_fault;
    action.sa_flags = SA_SIGINFO | SA_NODEFER;
    main_thread = pthread_self();
    const int signals[] = {SIGSEGV, SIGBUS, SIGILL};
    for (int i = 0; i < 3; ++i)
        if (sigaction(signals[i], &action, NULL)) out("INFO sigaction(%d) failed, errno %d", signals[i], errno);
}

int guarded(const void *code, uint64_t a, uint64_t b, uint64_t *value)
{
    sigset_t mask;
    pthread_sigmask(SIG_SETMASK, NULL, &mask);
    const int bad = guard_enter(code, a, b, value);
    if (bad) pthread_sigmask(SIG_SETMASK, &mask, NULL); // the handler never returned
    return bad;
}

uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

void sleep_ms(int ms)
{
    const uint64_t end = now_ns() + (uint64_t)ms * 1000000u;
    while (now_ns() < end) usleep(1000); // a signal ends usleep early
}

size_t flexible_free(void)
{
    size_t size = 0;
#ifndef __linux__
    (void)sceKernelAvailableFlexibleMemorySize(&size);
#endif
    return size;
}

void *find_symbol(const char *name)
{
#ifdef __linux__
    return dlsym(RTLD_DEFAULT, name);
#else
    int32_t modules[128];
    size_t count = 0;
    const int32_t status = sceKernelGetModuleList(modules, 128, &count);
    if (status)
    {
        out("INFO sceKernelGetModuleList returned 0x%08x", (unsigned)status);
        return NULL;
    }
    for (size_t i = 0; i < count && i < 128; ++i)
    {
        void *address = NULL;
        if (sceKernelDlsym(modules[i], name, &address) == 0 && address)
        {
            out("INFO %s found in module %#x", name, (unsigned)modules[i]);
            return address;
        }
    }
    out("INFO %s is in none of the %zu loaded modules", name, count);
    return NULL;
#endif
}
