// Steps 4 to 10: running with a moved %fs base.
//
// The system libraries of 8.40 use only three words through %fs: 0x10 (the thread), 0x28 (an abort
// code) and 0x38 (B itself). None reads %fs:0 or a negative offset. So a copy of the 0x40 bytes at B
// is enough for them, and the new base N can be anywhere with the guest's block below it.
//   A: N = T-0x40 in our TLS block, %fs:0 still holds T; the guest finds N in the slot
//   B: the same place, but %fs:0 holds N, as Linux code expects: the guest needs no patches
//   C: as B, in ordinary heap memory: our program needs no TLS block at all
// SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

typedef unsigned long long ull;
enum mode { PLAIN, MODE_A, MODE_B, MODE_C };
static const char *const mode_names[] = {"no shift", "shift A", "shift B", "shift C"};

struct shift
{
    enum mode mode;
    uint64_t seed, old, base;
    uint64_t self;                 // what %fs:0 must hold
    uint64_t was_new[8], was_old[8]; // the 0x40 bytes at N and at B
    char *memory;                  // mode C; the thread's creator frees it
};

// Fills in s and the memory at the new base. %fs is not changed yet.
static int prepare(struct shift *s, enum mode mode, uint64_t seed)
{
    const uint64_t top = FS_READ(0);
    s->mode = mode;
    s->seed = seed;
    s->old = fs_base();
    if (!s->old) return -1;
    if (mode == MODE_C)
    {
        if (posix_memalign((void **)&s->memory, 64, BLOCK_SIZE)) return -1;
        s->base = (uint64_t)s->memory + BLOCK_SIZE - HEAD_SIZE;
    }
    else s->base = top - HEAD_SIZE;
    memcpy((void *)s->base, (void *)s->old, HEAD_SIZE);
    if (mode == MODE_B || mode == MODE_C) *(uint64_t *)s->base = s->base;
    s->self = *(uint64_t *)s->base;
    *(uint64_t *)(s->base + SLOT) = s->base;
    block_fill((char *)s->base - GUEST_SIZE, GUEST_SIZE, seed);
    memcpy(s->was_new, (void *)s->base, HEAD_SIZE);
    memcpy(s->was_old, (void *)s->old, HEAD_SIZE);
    return 0;
}

static int shift_on(const struct shift *s) { return s->mode == PLAIN ? 0 : set_fs_base(s->base); }
static int shift_off(const struct shift *s) { return s->mode == PLAIN ? 0 : set_fs_base(s->old); }

// Offsets the Linux program really uses, and both ends of its block.
#define EACH_OFFSET(X) \
    X(-0xfca0) X(-0xf4a0) X(-0x1c68) X(-0x1c48) X(-0x588) X(-0x3e8) X(-0x28) X(-0x8)

// What guest code would read wrongly. Bit 0..7: the offsets above; 8: the slot; 9: %fs:0; 10: canary.
static unsigned guest_wrong(const struct shift *s)
{
    unsigned wrong = 0, bit = 0;
    if (s->mode == PLAIN) return 0;
#define CHECK(offset) wrong |= (unsigned)(FS_READ(offset) != pattern(s->seed, (GUEST_SIZE + (offset)) / 8)) << bit++;
    EACH_OFFSET(CHECK)
#undef CHECK
    wrong |= (unsigned)(FS_READ(SLOT) != s->base) << 8;
    wrong |= (unsigned)(FS_READ(0) != s->self) << 9;
    wrong |= (unsigned)(FS_READ(0x28) != s->was_new[5]) << 10;
    return wrong;
}

// Everything at once: %fs, the guest's whole block. 0 = good.
static int state_wrong(const struct shift *s)
{
    return guest_wrong(s) || fs_base() != (s->mode == PLAIN ? s->old : s->base) ||
           block_wrong((char *)s->base - GUEST_SIZE, GUEST_SIZE, s->seed);
}

// Logs which of the 0x40 bytes changed at N or B, and remembers the new values.
static void show_changes(struct shift *s, const char *during)
{
    const uint64_t *now_new = (const uint64_t *)s->base, *now_old = (const uint64_t *)s->old;
    for (int i = 0; i < 8; ++i)
    {
        if (now_new[i] != s->was_new[i])
            out("INFO '%s' changed N+%#x: %#llx -> %#llx%s", during, i * 8, (ull)s->was_new[i], (ull)now_new[i], i == 5 ? " (canary)" : "");
        if (now_old[i] != s->was_old[i])
            out("INFO '%s' changed B+%#x: %#llx -> %#llx", during, i * 8, (ull)s->was_old[i], (ull)now_old[i]);
        s->was_new[i] = now_new[i];
        s->was_old[i] = now_old[i];
    }
}

// ---- step 4: move, read, move back. Between the two moves there is no library call but the one
// that asks for the base.

struct once { struct shift s; int prepared, on, off; uint64_t asked, restored; unsigned wrong; };
static void *once_run(void *argument)
{
    struct once *o = argument;
    o->prepared = prepare(&o->s, o->s.mode, 0x44) == 0;
    if (!o->prepared) return NULL;
    o->on = shift_on(&o->s);
    if (o->on) return NULL;
    o->asked = fs_base();
    o->wrong = guest_wrong(&o->s);
    o->off = shift_off(&o->s);
    o->restored = fs_base();
    return NULL;
}

static void step_once(enum mode mode)
{
    struct once o = {.s = {.mode = mode}};
    void *thread[2];
    if (thread_start(KIND_256K, thread, once_run, &o)) { result(0, "thread not created"); return; }
    thread_finish(KIND_256K, thread);
    result(o.prepared, "prepared: B %#llx, N %#llx", (ull)o.s.old, (ull)o.s.base);
    if (!o.prepared) return;
    result(!o.on && o.asked == o.s.base, "moved (answer %d), the system then says %#llx", o.on, (ull)o.asked);
    result(!o.on && !o.wrong, "guest-style reads through %%fs, bad ones: %#x", o.wrong);
    result(!o.off && o.restored == o.s.old, "moved back (answer %d), the system says %#llx; the thread ended", o.off, (ull)o.restored);
    out("INFO %%fs:0x28 is %#llx, %%fs:0 is %#llx", (ull)o.s.was_new[5], (ull)o.s.self);
    free(o.s.memory);
}

// ---- step 5: things to do with the system. Each returns 0 or a number that says what failed.

static volatile int signal_count, signal_bad;
static void on_signal(int number)
{
    (void)number;
    // The guest's block must be the interrupted thread's: its first and last word belong together.
    const uint64_t first = FS_READ(-0xfca0), last = FS_READ(-0x8);
    if (last - first != GUEST_SIZE / 8 - 1 || !first) __atomic_fetch_add(&signal_bad, 1, __ATOMIC_SEQ_CST);
    __atomic_fetch_add(&signal_count, 1, __ATOMIC_SEQ_CST);
}
static void on_plain_signal(int number) { (void)number; __atomic_fetch_add(&signal_count, 1, __ATOMIC_SEQ_CST); }
static int catch_signal(int plain)
{
    struct sigaction action;
    memset(&action, 0, sizeof action);
    action.sa_handler = plain ? on_plain_signal : on_signal;
    signal_count = signal_bad = 0;
    return sigaction(SIGUSR1, &action, NULL);
}

static int act_heap(void)
{
    void *blocks[64] = {0};
    int bad = 0;
    for (unsigned i = 0; i < 4000; ++i)
    {
        free(blocks[i % 64]);
        blocks[i % 64] = malloc(16 + i * 37 % 5000);
        if (blocks[i % 64]) memset(blocks[i % 64], 0xee, 16);
        else bad = 1;
    }
    for (int i = 0; i < 64; ++i) free(blocks[i]);
    return bad;
}

struct waiting { pthread_mutex_t mutex; pthread_cond_t wake; pthread_rwlock_t rw; int ready, shared; };
static void *partner(void *argument)
{
    struct waiting *w = argument;
    usleep(5000);
    pthread_mutex_lock(&w->mutex);
    w->ready = 1;
    pthread_cond_signal(&w->wake);
    pthread_mutex_unlock(&w->mutex);
    for (int i = 0; i < 2000; ++i)
    {
        pthread_rwlock_wrlock(&w->rw);
        ++w->shared;
        pthread_rwlock_unlock(&w->rw);
    }
    return NULL;
}
static int act_locks(void)
{
    struct waiting w = {.ready = 0};
    pthread_t thread;
    int bad = 0;
    pthread_mutex_init(&w.mutex, NULL);
    pthread_cond_init(&w.wake, NULL);
    pthread_rwlock_init(&w.rw, NULL);
    pthread_mutex_lock(&w.mutex);
    if (pthread_create(&thread, NULL, partner, &w)) { pthread_mutex_unlock(&w.mutex); return 1; }
    while (!w.ready) if (pthread_cond_wait(&w.wake, &w.mutex)) { bad = 2; break; }
    if (pthread_mutex_unlock(&w.mutex)) bad = 3;
    for (int i = 0; i < 2000; ++i)
    {
        if (pthread_rwlock_wrlock(&w.rw)) bad = 4;
        ++w.shared;
        if (pthread_rwlock_unlock(&w.rw)) bad = 5;
    }
    pthread_join(thread, NULL);
    if (w.shared != 4000) bad = 6;
    pthread_rwlock_destroy(&w.rw);
    pthread_cond_destroy(&w.wake);
    pthread_mutex_destroy(&w.mutex);
    return bad;
}

static int act_sleep(void)
{
    const uint64_t began = now_ns();
    usleep(30000);
    return now_ns() - began < 20000000u;
}
static int act_busy(void) { const uint64_t end = now_ns() + 200000000u; while (now_ns() < end) {} return 0; }

static int act_file(void)
{
    char path[128], data[256];
    int bad = 0;
    memset(data, 7, sizeof data);
    snprintf(path, sizeof path, "%s/rs3n-probe-tls.tmp", work_dir);
    const int file = open(path, O_RDWR | O_CREAT | O_TRUNC, 0666);
    if (file < 0) return 1;
    for (int i = 0; i < 64; ++i) if (write(file, data, sizeof data) != sizeof data) bad = 2;
    if (fsync(file)) bad = 3;
    if (lseek(file, 0, SEEK_SET) || read(file, data, 100) != 100 || data[50] != 7) bad = 4;
    close(file);
    unlink(path);
    errno = 0;
    if (open(path, O_RDONLY) >= 0 || errno != ENOENT) bad = 5;
    errno = 0;
    if (read(-1, data, 1) >= 0 || errno != EBADF) bad = 6;
    return bad;
}

static int act_socket(void)
{
    struct sockaddr_in at;
    socklen_t size = sizeof at;
    const struct timeval limit = {.tv_sec = 3};
    char text[8] = "";
    int bad = 0, other = -1;
    const int server = socket(AF_INET, SOCK_STREAM, 0), client = socket(AF_INET, SOCK_STREAM, 0);
    memset(&at, 0, sizeof at);
#ifndef __linux__
    at.sin_len = sizeof at;
#endif
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (server < 0 || client < 0) bad = 1;
    else if (bind(server, (struct sockaddr *)&at, sizeof at) || listen(server, 1) || getsockname(server, (struct sockaddr *)&at, &size)) bad = 2;
    else if (connect(client, (struct sockaddr *)&at, sizeof at)) bad = 3;
    else if ((other = accept(server, NULL, NULL)) < 0) bad = 4;
    else
    {
        setsockopt(other, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        if (send(client, "hello", 5, 0) != 5 || recv(other, text, 5, 0) != 5 || strcmp(text, "hello")) bad = 5;
    }
    if (bad) out("INFO socket errno %d", errno);
    if (other >= 0) close(other);
    if (client >= 0) close(client);
    if (server >= 0) close(server);
    return bad;
}

static int act_printf(void)
{
    char text[32];
    printf("probe: printf %d %s %.3f\n", 1, "text", 2.5);
    fflush(stdout);
    snprintf(text, sizeof text, "%d %.3f", 1, 2.5);
    return strcmp(text, "1 2.500") != 0;
}

static void *child(void *argument)
{
    *(uint64_t *)argument = fs_base();
    return argument;
}
static int act_thread(void)
{
    pthread_t thread;
    uint64_t base = 0;
    void *answer = NULL;
    if (pthread_create(&thread, NULL, child, &base)) return 1;
    if (pthread_join(thread, &answer) || answer != &base) return 2;
    return base == 0 || base == fs_base() ? 3 : 0;
}

static pthread_key_t key;
static volatile int key_destroyed;
static void key_end(void *value) { (void)value; __atomic_fetch_add(&key_destroyed, 1, __ATOMIC_SEQ_CST); }
static int act_specific(void)
{
    static int mark;
    if (pthread_setspecific(key, &mark)) return 1;
    return pthread_getspecific(key) == &mark ? 0 : 2; // key_end runs when the thread ends
}

static int act_raise(void)
{
    const int before = signal_count;
    if (raise(SIGUSR1)) return 1;
    return signal_count == before + 1 ? 0 : 2;
}
struct call { pthread_t target; };
static void *signal_other(void *argument)
{
    usleep(10000);
    pthread_kill(((struct call *)argument)->target, SIGUSR1); // it is asleep
    usleep(20000);
    pthread_kill(((struct call *)argument)->target, SIGUSR1); // it is computing
    return NULL;
}
static int act_signals(void)
{
    struct call call = {pthread_self()};
    pthread_t thread;
    const int before = signal_count;
    if (pthread_create(&thread, NULL, signal_other, &call)) return 1;
    usleep(20000);
    const uint64_t end = now_ns() + 1000000000u;
    while (signal_count < before + 2 && now_ns() < end) {}
    pthread_join(thread, NULL);
    return signal_count == before + 2 ? 0 : 2;
}

static int act_modules(void)
{
#ifdef __linux__
    return find_symbol("malloc") == NULL;
#else
    int32_t modules[128];
    size_t count = 0;
    void *address = NULL;
    if (sceKernelGetModuleList(modules, 128, &count) || !count) return 1;
    int found = 0;
    for (size_t i = 0; i < count && i < 128; ++i) found |= sceKernelDlsym(modules[i], "malloc", &address) == 0;
    out("INFO %zu modules, 'malloc' %s by name", count, found ? "found" : "not found");
    return 0;
#endif
}
static int act_cpp(void)
{
    if (cpp_touch(5) != 105) return 1;
    return cpp_touch(7) != 112 ? 2 : 0;
}
static int act_clock(void)
{
    struct timespec t;
    struct timeval v;
    uint64_t last = 0;
    for (int i = 0; i < 10000; ++i)
    {
        const uint64_t now = now_ns();
        if (now < last) return 1;
        last = now;
    }
    return clock_gettime(CLOCK_REALTIME, &t) || gettimeofday(&v, NULL) ? 2 : 0;
}
static int act_map(void)
{
    char *p = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) return 1;
    p[12345] = 1;
    return munmap(p, 1 << 20) ? 2 : 0;
}

static const struct { const char *name; int (*act)(void); } acts[] = {
    {"clock", act_clock}, {"busy loop", act_busy}, {"sleep", act_sleep}, {"malloc", act_heap}, {"mmap", act_map},
    {"mutex, condition, rwlock", act_locks}, {"file and errno", act_file}, {"printf", act_printf}, {"thread", act_thread},
    {"thread-specific", act_specific}, {"C++ thread_local", act_cpp}, {"modules", act_modules}, {"localhost socket", act_socket},
    {"raise", act_raise}, {"signals from outside", act_signals}};

struct job { struct shift s; const char *doing; int ready, bad, done; void *thread[2]; };

// Does everything above, in the calling thread, with the shift on.
static void use_system(struct job *j)
{
    if (prepare(&j->s, j->s.mode, 0x55)) { j->bad = 1; j->doing = "prepare"; return; }
    if (shift_on(&j->s)) { j->bad = 1; j->doing = "moving %fs"; return; }
    j->ready = 1;
    for (size_t i = 0; i < sizeof acts / sizeof acts[0]; ++i)
    {
        j->doing = acts[i].name;
        out("INFO doing: %s", acts[i].name); // a crash then names it
        const pthread_t self = pthread_self();
        const int failed = acts[i].act();
        const int wrong = state_wrong(&j->s);
        const int other = !pthread_equal(self, pthread_self());
        if (failed || wrong || other)
        {
            result(0, "%s: answer %d, guest's view wrong %d, thread mixed up %d", acts[i].name, failed, wrong, other);
            ++j->bad;
        }
        show_changes(&j->s, acts[i].name);
    }
    if (shift_off(&j->s)) ++j->bad;
    j->doing = "ending";
}

static void *use_thread(void *argument)
{
    use_system(argument);
    __atomic_store_n(&((struct job *)argument)->done, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void step_use(enum mode mode)
{
    struct job *j = calloc(1, sizeof *j);
    j->s.mode = mode;
    if (catch_signal(mode == PLAIN)) result(0, "sigaction failed, errno %d", errno);
    if (pthread_key_create(&key, key_end)) result(0, "no key");
    key_destroyed = cpp_destroyed = 0;
    if (thread_start(KIND_256K, j->thread, use_thread, j)) { result(0, "thread not created"); return; }
    const uint64_t limit = now_ns() + 30000000000u;
    while (!__atomic_load_n(&j->done, __ATOMIC_SEQ_CST) && now_ns() < limit) usleep(1000);
    if (!j->done)
    {
        result(0, "stuck for 30 s while doing '%s'; the thread is left behind", j->doing ? j->doing : "?");
        return;
    }
    thread_finish(KIND_256K, j->thread);
    pthread_key_delete(key);
    result(j->ready && !j->bad, "%s: all %zu uses of the system worked, %d did not", mode_names[mode], sizeof acts / sizeof acts[0], j->bad);
    result(signal_count == 3 && !signal_bad, "%d of 3 signals handled, %d with a wrong %%fs", signal_count, signal_bad);
    result(key_destroyed == 1 && cpp_destroyed == 1, "destructors at the end: thread-specific %d, C++ %d (1 each expected)", key_destroyed, cpp_destroyed);
    free(j->s.memory);
    free(j);
}

// ---- step 6: threads that end with the shift on or off

struct ending { struct shift s; int restore, good; };
static void *ending_run(void *argument)
{
    struct ending *e = argument;
    if (prepare(&e->s, e->s.mode, 0x66) || shift_on(&e->s)) return NULL;
    void *p = malloc(100);
    usleep(1);
    e->good = p && !state_wrong(&e->s);
    free(p);
    pthread_setspecific(key, e); // its destructor runs after this function
    if (e->restore) e->good &= shift_off(&e->s) == 0;
    return NULL;
}

static void step_endings(enum mode mode)
{
    static uint64_t bases[200];
    for (int restore = 1; restore >= 0; --restore)
    {
        int made = 0, good = 0, places = 0;
        out("INFO 200 threads that end with %%fs %s", restore ? "moved back" : "still moved");
        pthread_key_create(&key, key_end);
        key_destroyed = 0;
        const size_t before = flexible_free();
        for (; made < 200; ++made)
        {
            struct ending e = {.s = {.mode = mode}, .restore = restore};
            void *thread[2];
            const int bad = thread_start(KIND_DEFAULT, thread, ending_run, &e);
            if (bad) { result(0, "thread %d not created, error %d", made, bad); break; }
            thread_finish(KIND_DEFAULT, thread);
            good += e.good;
            free(e.s.memory);
            int i = 0;
            while (i < places && bases[i] != e.s.old) ++i;
            if (i == places) bases[places++] = e.s.old;
        }
        pthread_key_delete(key);
        result(good == 200 && key_destroyed == 200, "%s: %d of 200 good, %d destructors ran", restore ? "moved back" : "still moved", good, key_destroyed);
        out("INFO %d different B, flexible memory %zu -> %zu KB", places, before >> 10, flexible_free() >> 10);
    }
}

// ---- step 7: the main thread

static void step_main(enum mode mode)
{
    static struct job j;
    memset(&j, 0, sizeof j);
    j.s.mode = mode;
    if (catch_signal(mode == PLAIN)) result(0, "sigaction failed, errno %d", errno);
    pthread_key_create(&key, key_end);
    use_system(&j);
    pthread_setspecific(key, NULL);
    pthread_key_delete(key);
    result(j.ready && !j.bad, "main thread, %s: all uses of the system worked, %d did not (last: %s)", mode_names[mode], j.bad, j.doing);
    result(fs_base() == j.s.old, "%%fs is back at B");
    free(j.s.memory);
    block_fill(tls_block(), BLOCK_SIZE, 1);
}

// ---- step 8: many at once

struct load { struct shift s; int failed; long rounds, wrong; int up; void *thread[2]; };
static pthread_mutex_t shared_lock = PTHREAD_MUTEX_INITIALIZER;
static long shared_count;
static int load_stop, load_leave;

static void *load_run(void *argument)
{
    struct load *l = argument;
    unsigned random = (unsigned)l->s.seed * 7919u;
    if (prepare(&l->s, l->s.mode, l->s.seed) || shift_on(&l->s)) { l->failed = 1; return NULL; }
    __atomic_store_n(&l->up, 1, __ATOMIC_SEQ_CST);
    while (!__atomic_load_n(&load_stop, __ATOMIC_SEQ_CST))
    {
        random = random * 1103515245u + 12345u;
        void *p = malloc(16 + random % 3000);
        pthread_mutex_lock(&shared_lock);
        ++shared_count;
        pthread_mutex_unlock(&shared_lock);
        if (random >> 16 & 1) usleep(random >> 20 & 255);
        free(p);
        l->wrong += state_wrong(&l->s) != 0;
        ++l->rounds;
    }
    while (!__atomic_load_n(&load_leave, __ATOMIC_SEQ_CST)) usleep(1000); // no signal may meet an ended thread
    l->failed = shift_off(&l->s) != 0;
    return NULL;
}

static void step_load(enum mode mode)
{
    static struct load loads[16];
    int count = 0, failed = 0, sent = 0;
    long rounds = 0, wrong = 0;
    memset(loads, 0, sizeof loads);
    shared_count = load_stop = load_leave = 0;
    if (catch_signal(0)) result(0, "sigaction failed, errno %d", errno);
    for (; count < 16; ++count)
    {
        loads[count].s.mode = mode;
        loads[count].s.seed = 0x800u + (unsigned)count;
        if (thread_start(KIND_DEFAULT, loads[count].thread, load_run, &loads[count])) { result(0, "thread %d not created", count); break; }
    }
    const uint64_t end = now_ns() + 5000000000u;
    while (now_ns() < end)
    {
        for (int i = 0; i < count; ++i)
            if (__atomic_load_n(&loads[i].up, __ATOMIC_SEQ_CST)) sent += pthread_kill(*(pthread_t *)loads[i].thread, SIGUSR1) == 0;
        usleep(5000);
    }
    __atomic_store_n(&load_stop, 1, __ATOMIC_SEQ_CST);
    sleep_ms(200);
    __atomic_store_n(&load_leave, 1, __ATOMIC_SEQ_CST);
    for (int i = 0; i < count; ++i)
    {
        thread_finish(KIND_DEFAULT, loads[i].thread);
        failed += loads[i].failed;
        rounds += loads[i].rounds;
        wrong += loads[i].wrong;
        free(loads[i].s.memory);
    }
    result(count == 16 && !failed && !wrong && rounds && shared_count == rounds, "16 threads: %ld rounds, %ld with a wrong %%fs or block, %d threads failed",
           rounds, wrong, failed);
    result(signal_count > 0 && !signal_bad, "%d signals sent, %d handled (some merge), %d with a wrong %%fs", sent, signal_count, signal_bad);
}

// ---- step 9: guest-like machine code

static uint64_t host_function(uint64_t value)
{
    char text[32];
    snprintf(text, sizeof text, "%.1f", (double)value);
    if (value % 1000 == 0) usleep(1);
    return value * 3;
}
struct guest { struct shift s; int prepared, wrong; long rounds; void *thread[2]; };
static void *guest_run(void *argument)
{
    struct guest *g = argument;
    uint64_t (*slot)(void) = (uint64_t(*)(void))(uintptr_t)guest_code[0];
    uint64_t (*code)(uint64_t, uint64_t) = (uint64_t(*)(uint64_t, uint64_t))(uintptr_t)guest_code[1];
    if (prepare(&g->s, g->s.mode, g->s.seed) || shift_on(&g->s)) return NULL;
    g->prepared = 1;
    const uint64_t word = pattern(g->s.seed, (GUEST_SIZE - 0x1c48) / 8);
    for (uint64_t i = 0; i < 50000; ++i, ++g->rounds)
        g->wrong += slot() != g->s.base || code(i, (uint64_t)(uintptr_t)host_function) != i * 3 + word;
    (void)shift_off(&g->s);
    return NULL;
}

static void step_guest(enum mode mode)
{
    static struct guest guests[2];
    if (!guest_code[0]) { out("INFO skipped: no executable memory"); return; }
    memset(guests, 0, sizeof guests);
    int started = 0;
    for (; started < 2; ++started)
    {
        guests[started].s.mode = mode;
        guests[started].s.seed = 0x900u + (unsigned)started;
        if (thread_start(KIND_256K, guests[started].thread, guest_run, &guests[started])) { result(0, "thread not created"); break; }
    }
    for (int i = 0; i < started; ++i)
    {
        thread_finish(KIND_256K, guests[i].thread);
        result(guests[i].prepared && guests[i].rounds == 50000 && !guests[i].wrong,
               "thread %d: guest code with canary, block, slot and callback, %ld rounds, %d wrong", i, guests[i].rounds, guests[i].wrong);
        free(guests[i].s.memory);
    }
}

// ---- step 10: the price of moving %fs

static void step_cost(void)
{
    enum { ROUNDS = 100000 };
    const uint64_t base = fs_base();
    int bad = 0;
    uint64_t began = now_ns();
    for (int i = 0; i < ROUNDS; ++i) bad += set_fs_base(base) != 0; // to where it is: nothing can go wrong between
    const double set = (double)(now_ns() - began) / ROUNDS;
    began = now_ns();
    for (int i = 0; i < ROUNDS; ++i) bad += fs_base() != base;
    result(!bad, "setting %%fs costs %.0f ns, asking for it %.0f ns", set, (double)(now_ns() - began) / ROUNDS);
}

static void run_modes(const char *title, void (*step)(enum mode), int plain_too)
{
    for (int mode = plain_too ? PLAIN : MODE_A; mode <= MODE_C; ++mode)
    {
        char name[64];
        snprintf(name, sizeof name, "%s, %s", title, mode_names[mode]);
#ifdef __linux__
        // glibc keeps far more than 0x40 bytes behind %fs, so its functions cannot run shifted.
        if (mode != PLAIN && step != step_once) { out("INFO not on Linux: %s", name); continue; }
#endif
        if (step_begin(name)) step((enum mode)mode);
    }
}

void run_shift_steps(void)
{
    run_modes("4 move and back", step_once, 0);
    run_modes("5 use the system", step_use, 1);
    run_modes("6 thread ends", step_endings, 0);
    run_modes("7 main thread", step_main, 1);
    run_modes("8 load", step_load, 0);
    run_modes("9 guest code", step_guest, 0);
    RUN("10 cost", step_cost);
}
