// Steps 1 and 3: the console's %fs base (B), the pointer it keeps at %fs:0 (T, where the program's
// thread-local block ends), and our block below T in every kind of thread. %fs is not changed here.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef unsigned long long ull;

uint64_t pattern(uint64_t seed, size_t index) { return seed ? (seed << 32 | 0x5a000000u) + index : 0; }

size_t block_wrong(const char *block, size_t size, uint64_t seed)
{
    const volatile uint64_t *q = (const volatile uint64_t *)block;
    size_t wrong = 0;
    for (size_t i = 0; i < size / 8; ++i) wrong += q[i] != pattern(seed, i);
    return wrong;
}

void block_fill(char *block, size_t size, uint64_t seed)
{
    volatile uint64_t *q = (volatile uint64_t *)block;
    for (size_t i = 0; i < size / 8; ++i) q[i] = pattern(seed, i);
}

// ---- facts

static const char *meaning(uint64_t value, uint64_t base, uint64_t top)
{
    char byte;
    if (!value) return "";
    if (value == base) return " =B";
    if (value == top) return " =T";
    if (value == (uint64_t)pthread_self()) return " =pthread_self";
    if (value > base && value < base + 0x4000) return " in B's page";
    return value > 0xffff && value < 1ull << 47 && safe_read((void *)value, &byte, 1) == 0 ? " pointer" : "";
}

static void *facts(void *argument)
{
    const char *who = argument;
    const uint64_t base = fs_base(), top = FS_READ(0);
    char *b = (char *)base, *t = (char *)top;
    int zeros = 0;
    char byte;
    out("INFO %s: B %#llx, T %#llx, T-B %lld, pthread_self %#llx, stack %p", who, (ull)base, (ull)top, (long long)(top - base),
        (ull)pthread_self(), (void *)&who);
    if (!base) return NULL;
    size_t below = 0;
    while (below < 0x40000 && safe_read(t - below - 1, &byte, 1) == 0) below += 0x1000;
    out("INFO %s: mapped from B on: %#zx (looked at 0x4000); below T: %#zx; from T on: %#zx", who, mapped_after(b, 0x4000), below,
        mapped_after(t, 0x4000));
    for (int at = -0x100; at < 0x400; at += 16)
    {
        uint64_t q[2];
        if (safe_read(b + at, q, 16)) { out("INFO %s: B%+d not mapped", who, at); continue; }
        if (!q[0] && !q[1]) { ++zeros; continue; }
        out("INFO %s: B%+d: %016llx%s, %016llx%s", who, at, (ull)q[0], meaning(q[0], base, top), (ull)q[1], meaning(q[1], base, top));
    }
    out("INFO %s: the other %d lines of 16 bytes from B-256 to B+1024 are zero", who, zeros);
    size_t last = 0;
    const size_t size = mapped_after(b, 0x3f00);
    for (size_t at = 0x40; at + 8 <= size; at += 8)
        if (*(volatile uint64_t *)(b + at)) last = at;
    out("INFO %s: last word that is not zero is at B+%#zx", who, last);
    return NULL;
}

void step_facts(void)
{
    static const char *const names[] = {"thread 1", "thread 2", "thread 3"};
    result(fs_base() != 0, "the %%fs base can be asked for");
    facts("main");
    for (int i = 0; i < 3; ++i)
    {
        void *thread[2];
        if (thread_start(i == 2 ? KIND_SCE : KIND_DEFAULT, thread, facts, (void *)(uintptr_t)names[i])) result(0, "%s not created", names[i]);
        else thread_finish(i == 2 ? KIND_SCE : KIND_DEFAULT, thread);
    }
}

void step_block(void)
{
    char *top = (char *)FS_READ(0), *block = tls_block();
    result(block == top - BLOCK_SIZE, "our block %p = T-%#lx", (void *)block, (long)(top - block));
    const int mapped = mapped_after(block, BLOCK_SIZE) == BLOCK_SIZE;
    result(mapped, "the whole block is mapped");
    if (!mapped) return;
    const size_t dirty = block_wrong(block, BLOCK_SIZE, 0);
    result(dirty == 0, "zero at start (%zu of %d words are not)", dirty, BLOCK_SIZE / 8);
    if (dirty) return; // in use by something else: leave it alone
    block_fill(block, BLOCK_SIZE, 1);
    result(block_wrong(block, BLOCK_SIZE, 1) == 0, "writable, pattern reads back");
}

// The console's own record of the program (field layout known from the PS4).
void step_module(void)
{
#ifdef __linux__
    out("INFO not on this system");
#else
    static struct
    {
        uint64_t size;
        char name[256];
        int32_t handle;
        uint32_t tls_index;
        void *tls_init;
        uint32_t tls_init_size, tls_size, tls_offset, tls_align;
        uint8_t rest[1024];
    } info;
    info.size = 0x1a8;
    const int32_t status = sceKernelGetModuleInfoFromAddr(code_add, 2, &info);
    if (status) { out("INFO sceKernelGetModuleInfoFromAddr returned 0x%08x", (unsigned)status); return; }
    info.name[255] = 0;
    out("INFO module '%s' handle %d: TLS index %u, init size %#x, size %#x, offset %#x, align %#x", info.name, info.handle,
        info.tls_index, info.tls_init_size, info.tls_size, info.tls_offset, info.tls_align);
#endif
}

void step_get_addr(void)
{
    extern void *__tls_get_addr(void *index);
    uint64_t index[2] = {1, 0}; // module 1 is the program itself
    char *found = __tls_get_addr(index);
    result(found == tls_block(), "__tls_get_addr(module 1, 0) = %p, the block is at %p", (void *)found, (void *)tls_block());
}

// ---- threads

int thread_start(enum kind kind, void *thread, void *(*run)(void *), void *argument)
{
#ifndef __linux__
    if (kind == KIND_SCE) return scePthreadCreate(thread, NULL, run, argument, "probe");
#endif
    if (kind == KIND_DEFAULT || kind == KIND_SCE) return pthread_create((pthread_t *)thread, NULL, run, argument);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    int bad = pthread_attr_setstacksize(&attributes, kind == KIND_256K ? 256u << 10 : 8u << 20);
    if (!bad) bad = pthread_create((pthread_t *)thread, &attributes, run, argument);
    pthread_attr_destroy(&attributes);
    return bad;
}

void thread_finish(enum kind kind, void *thread)
{
#ifndef __linux__
    if (kind == KIND_SCE) { scePthreadJoin(*(void **)thread, NULL); return; }
#endif
    (void)kind;
    pthread_join(*(pthread_t *)thread, NULL);
}

struct worker { uint64_t seed, base, top; size_t dirty, wrong; int mapped; char *block; void *thread[2]; };
static int written, release;

static void *work(void *argument)
{
    struct worker *w = argument;
    w->base = fs_base();
    w->top = FS_READ(0);
    w->block = tls_block();
    w->mapped = mapped_after(w->block, BLOCK_SIZE) == BLOCK_SIZE;
    if (w->mapped) w->dirty = block_wrong(w->block, BLOCK_SIZE, 0);
    const int ours = w->mapped && !w->dirty;
    if (ours) block_fill(w->block, BLOCK_SIZE, w->seed);
    __atomic_fetch_add(&written, 1, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&release, __ATOMIC_SEQ_CST)) usleep(1000);
    if (ours) w->wrong = block_wrong(w->block, BLOCK_SIZE, w->seed);
    return NULL;
}

static int worker_good(const struct worker *w)
{
    return w->mapped && !w->dirty && !w->wrong && w->base && (char *)w->top - BLOCK_SIZE == w->block;
}

static void group(enum kind kind)
{
    static struct worker workers[8];
    int count = 0, good = 0, distinct = 1;
    memset(workers, 0, sizeof workers);
    written = release = 0;
    for (; count < 8; ++count)
    {
        workers[count].seed = 0x100u + (unsigned)count;
        const int bad = thread_start(kind, workers[count].thread, work, &workers[count]);
        if (bad) { result(0, "thread %d not created, error %#x", count, (unsigned)bad); break; }
    }
    const uint64_t limit = now_ns() + 10000000000u;
    while (__atomic_load_n(&written, __ATOMIC_SEQ_CST) < count && now_ns() < limit) usleep(1000);
    __atomic_store_n(&release, 1, __ATOMIC_SEQ_CST);
    for (int i = 0; i < count; ++i) thread_finish(kind, workers[i].thread);
    for (int i = 0; i < count; ++i)
    {
        const struct worker *w = &workers[i];
        out("INFO thread %d: B %#llx T %#llx block %p mapped %d dirty %zu lost %zu", i, (ull)w->base, (ull)w->top, (void *)w->block,
            w->mapped, w->dirty, w->wrong);
        good += worker_good(w);
        for (int j = 0; j < i; ++j)
            if (llabs((long long)(w->top - workers[j].top)) < BLOCK_SIZE) distinct = 0;
    }
    result(count == 8 && good == 8, "%d of 8 threads: block below T, mapped, zero at start, own values kept", good);
    result(distinct, "every thread has its own block");
    result(block_wrong(tls_block(), BLOCK_SIZE, 1) == 0, "the main thread's block is untouched");
}
void step_threads_default(void) { group(KIND_DEFAULT); }
void step_threads_8m(void) { group(KIND_8M); }
void step_threads_sce(void) { group(KIND_SCE); }

void step_recreate(void)
{
    int made = 0, good = 0;
    size_t dirty = 0;
    const size_t before = flexible_free();
    release = 1;
    for (; made < 200; ++made)
    {
        struct worker w = {.seed = 0x1000u + (unsigned)made};
        const int bad = thread_start(KIND_DEFAULT, w.thread, work, &w);
        if (bad) { result(0, "thread %d not created, error %#x", made, (unsigned)bad); break; }
        thread_finish(KIND_DEFAULT, w.thread);
        good += worker_good(&w);
        dirty += w.dirty != 0;
    }
    result(good == 200, "%d of 200 threads one after another were right, %zu started with old values", good, dirty);
    out("INFO flexible memory %zu -> %zu KB", before >> 10, flexible_free() >> 10);
}

// How many threads can live at once: each now costs its stack and the larger block.
static void *idle(void *argument)
{
    (void)argument;
    while (!__atomic_load_n(&release, __ATOMIC_SEQ_CST)) usleep(20000);
    return NULL;
}

void step_many_threads(void)
{
    static pthread_t threads[200];
    int count = 0, bad = 0;
    const size_t before = flexible_free();
    release = 0;
    while (count < 200 && !(bad = pthread_create(&threads[count], NULL, idle, NULL))) ++count;
    const size_t during = flexible_free();
    __atomic_store_n(&release, 1, __ATOMIC_SEQ_CST);
    for (int i = 0; i < count; ++i) pthread_join(threads[i], NULL);
    out("INFO %d threads at once (tried 200, error %d), %zu KB of flexible memory each; free after: %zu of %zu KB", count, bad,
        count ? (before - during) / 1024 / (size_t)count : 0, flexible_free() >> 10, before >> 10);
}
