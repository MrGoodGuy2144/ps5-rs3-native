// Steps 2, 3 and 11: executable memory, code in it, memory sizes. Uses only the ordinary system calls:
// nothing here writes to the kernel. SPDX-License-Identifier: GPL-3.0-or-later
#include "probe.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define MB ((size_t)1 << 20)
#define PAGE ((size_t)0x4000)
#define IMAGE_SIZE (34 * MB) // the Linux program's size
#define CODE_SIZE (16 * MB)  // the front part becomes code, the rest stays data
#define RX (PROT_READ | PROT_EXEC)
#define RWX (PROT_READ | PROT_WRITE | PROT_EXEC)

enum source { ANON, ANON_EXEC, FLEXIBLE, DIRECT };
enum change { NONE, MPROTECT, MPROTECT_SPLIT, SCE_MPROTECT };
struct method { const char *name; enum source source; enum change change; int protection; };
struct image { char *base; int64_t physical; };

// Where code is placed: the start, across a page border, the middle, the very end.
static const size_t places[] = {0, PAGE - 4, 5 * MB + 0x123, CODE_SIZE - 16};
static char *good_image;       // the first one that ran code; later steps use it
static const char *good_name;
static int good_writable;
static enum change good_change;

static uint64_t from_code(const char *start) { return (uint64_t)(uintptr_t)start; }

static int get_image(enum source source, struct image *image)
{
    void *base = NULL;
    image->physical = -1;
#ifndef __linux__
    if (source == FLEXIBLE)
    {
        const int32_t status = sceKernelMapNamedFlexibleMemory(&base, IMAGE_SIZE, PROT_READ | PROT_WRITE, 0, "probe");
        if (status) out("INFO sceKernelMapNamedFlexibleMemory returned 0x%08x", (unsigned)status);
        image->base = base;
        return status ? -1 : 0;
    }
    if (source == DIRECT)
    {
        // Memory type 12 and an address hint, as the Wine port does it.
        int32_t status = sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), IMAGE_SIZE, 0x10000, 12, &image->physical);
        if (status) { out("INFO sceKernelAllocateDirectMemory returned 0x%08x", (unsigned)status); return -1; }
        base = (void *)0x1000000000;
        status = sceKernelMapDirectMemory(&base, IMAGE_SIZE, PROT_READ | PROT_WRITE, 0, image->physical, 0x10000);
        if (status)
        {
            out("INFO sceKernelMapDirectMemory returned 0x%08x", (unsigned)status);
            sceKernelReleaseDirectMemory(image->physical, IMAGE_SIZE);
            return -1;
        }
        memset(base, 0, IMAGE_SIZE); // it comes with old contents
        image->base = base;
        return 0;
    }
#endif
    base = mmap(NULL, IMAGE_SIZE, source == ANON_EXEC ? RWX : PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (base == MAP_FAILED) { out("INFO mmap failed, errno %d (%s)", errno, strerror(errno)); return -1; }
    image->base = base;
    return 0;
}

static void drop_image(const struct image *image)
{
#ifndef __linux__
    if (image->physical >= 0)
    {
        sceKernelMunmap(image->base, IMAGE_SIZE);
        sceKernelReleaseDirectMemory(image->physical, IMAGE_SIZE);
        return;
    }
#endif
    munmap(image->base, IMAGE_SIZE);
}

// 0 if the system said yes.
static int protect(enum change change, char *address, size_t size, int protection)
{
    const uint64_t began = now_ns();
    int bad = 0;
    if (change == NONE) return 0;
    if (change == SCE_MPROTECT)
    {
#ifndef __linux__
        const int32_t status = sceKernelMprotect(address, size, protection);
        bad = status != 0;
        if (bad) out("INFO sceKernelMprotect(%#x) returned 0x%08x", protection, (unsigned)status);
#endif
    }
    else
    {
        if (change == MPROTECT_SPLIT && mprotect(address, size, PROT_READ))
            out("INFO mprotect(read) failed, errno %d (%s)", errno, strerror(errno));
        bad = mprotect(address, size, protection) != 0;
        if (bad) out("INFO mprotect(%#x) failed, errno %d (%s)", protection, errno, strerror(errno));
    }
    if (!bad) out("INFO protection %#x granted for %zu KB in %llu us", protection, size >> 10,
                  (unsigned long long)(now_ns() - began) / 1000);
    return bad;
}

static void show_protection(void *address)
{
#ifdef __linux__
    (void)address;
#else
    void *start = NULL, *end = NULL;

    uint32_t protection = 0;
    const int32_t status = sceKernelQueryMemoryProtection(address, &start, &end, &protection);
    out("INFO the system lists %p as %p-%p protection %#x (status 0x%08x)", address, start, end, protection, (unsigned)status);
#endif
}

static uint64_t write_word(uint64_t address, uint64_t value) { *(volatile uint64_t *)address = value; return 0; }
static uint64_t load_byte(uint64_t address, uint64_t unused) { (void)unused; return *(volatile uint8_t *)address; }
// Writes through a caught call: 0, or -1 after a fault.
static int try_write(char *address, uint64_t value)
{
    uint64_t unused;
    return guarded((const void *)(uintptr_t)write_word, from_code(address), value, &unused);
}

static void put(char *to, const char *from, const char *end) { memcpy(to, from, (size_t)(end - from)); }

static double call_ns(const char *code)
{
    uint32_t (*volatile call)(uint32_t) = (uint32_t(*)(uint32_t))(uintptr_t)code;
    volatile uint32_t sum = 0;
    const uint64_t began = now_ns();
    for (uint32_t i = 0; i < 2000000; ++i) sum += call(i);
    return (double)(now_ns() - began) / 2e6;
}

static void try_method(const struct method *m)
{
    struct image image;
    if (get_image(m->source, &image)) { result(0, "%s: no memory", m->name); return; }
    char *base = image.base;
    out("INFO memory at %p", (void *)base);
    for (size_t i = 0; i < sizeof places / sizeof places[0]; ++i) put(base + places[i], code_add, code_add_end);
    *(uint64_t *)(base + CODE_SIZE) = 0x1234;
    if (protect(m->change, base, CODE_SIZE, m->protection))
    {
        result(0, "%s: refused", m->name);
        drop_image(&image);
        return;
    }
    show_protection(base);
    int ran = 0;
    for (size_t i = 0; i < sizeof places / sizeof places[0]; ++i)
    {
        uint64_t value = 0;
        if (guarded(base + places[i], 1000 + i, 0, &value))
        {
            out("INFO code at +%#zx: fault, signal %d, address %p", places[i], fault_signal, fault_address);
            break; // the others would only repeat it
        }
        ran += (uint32_t)value == 0x1234 + 1000 + i;
    }
    const int good = ran == sizeof places / sizeof places[0];
    result(good, "%s: code ran at %d of %zu places", m->name, ran, sizeof places / sizeof places[0]);
    const int data_bad = try_write(base + CODE_SIZE, 0x5678) || try_write(base + IMAGE_SIZE - 8, 0x5678);
    result(!data_bad, "%s: the data part behind the code is still writable", m->name);
    if (good && m->protection & PROT_WRITE)
    {
        // Change the number in the lea instruction, then call it again.
        const uint32_t number = 0x4321;
        uint64_t value = 0, word;
        memcpy(&word, base, 8);
        memcpy((char *)&word + 2, &number, 4);
        const int bad = try_write(base, word) || guarded(base, 1, 0, &value);
        result(!bad && (uint32_t)value == 0x4322, "%s: code rewritten in place runs", m->name);
        put(base, code_add, code_add_end);
    }
    if (good && m->change != NONE && !(m->protection & PROT_WRITE))
    {
        // A page shared by code and data needs all three rights.
        put(base + CODE_SIZE, code_add, code_add_end);
        uint64_t value = 0;
        if (protect(m->change, base + CODE_SIZE, PAGE, RWX)) out("INFO %s: a single RWX page is refused", m->name);
        else
        {
            const int bad = guarded(base + CODE_SIZE, 1, 0, &value) || try_write(base + CODE_SIZE + 64, 1);
            out("INFO %s: a single RWX page next to it %s", m->name, bad || (uint32_t)value != 0x1235 ? "does NOT work" : "works");
        }
    }
    if (good) out("INFO %s: %.2f ns per call", m->name, call_ns(base));
    if (good && !good_image)
    {
        good_image = base; // kept for the later steps
        good_name = m->name;
        good_change = m->change;
        good_writable = (m->protection & PROT_WRITE) != 0;
        return;
    }
    drop_image(&image);
}

#ifndef __linux__
static void step_jit(void)
{
    int fd = -1;
    void *address = NULL;
    int32_t status = sceKernelJitCreateSharedMemory("rs3n-probe", 0x10000, RWX, &fd);
    out("INFO sceKernelJitCreateSharedMemory returned 0x%08x", (unsigned)status);
    if (status) return;
    status = sceKernelJitMapSharedMemory(fd, RX, &address);
    out("INFO sceKernelJitMapSharedMemory returned 0x%08x, address %p", (unsigned)status, address);
    if (!status) sceKernelMunmap(address, 0x10000);
    close(fd);
}
#endif

// ---- code in that memory calls back into the program

static uint64_t called_back(uint64_t value)
{
    char text[32];
    snprintf(text, sizeof text, "%.1f", (double)value); // needs an aligned stack
    return value * 2 + (text[0] == '7');
}

char *guest_code[2];

static void *thread_code(void *argument)
{
    uint64_t (*call)(uint64_t, uint64_t) = (uint64_t(*)(uint64_t, uint64_t))(uintptr_t)(good_image + 0x8000);
    *(int *)argument = call(7, (uint64_t)(uintptr_t)called_back) == 15;
    return NULL;
}

static void step_callbacks(void)
{
    if (!good_image) { out("INFO skipped: no method gave executable memory"); return; }
    char *page = good_image + 0x8000;
    out("INFO using '%s' at %p", good_name, (void *)good_image);
    // The page must be writable again to add code, as a program loader would do.
    if (!good_writable && protect(good_change, page, PAGE, PROT_READ | PROT_WRITE)) { result(0, "code page not writable again"); return; }
    put(page, code_call, code_call_end);
    put(page + 64, code_slot, code_slot_end);
    put(page + 128, code_guest, code_guest_end);
    if (!good_writable && protect(good_change, page, PAGE, RX)) { result(0, "code page not executable again"); return; }
    uint64_t value = 0;
    const int bad = guarded(page, 7, (uint64_t)(uintptr_t)called_back, &value);
    result(!bad && value == 15, "code in that memory calls back into the program");
    if (bad) return;
    guest_code[0] = page + 64;
    guest_code[1] = page + 128;
    pthread_t thread;
    int good = 0;
    if (pthread_create(&thread, NULL, thread_code, &good) == 0) pthread_join(thread, NULL);
    result(good, "the same in a new thread");
}

void run_exec_steps(void)
{
    static const struct method methods[] = {
        {"anon + mprotect RX", ANON, MPROTECT, RX},
        {"anon + mprotect R then RX", ANON, MPROTECT_SPLIT, RX},
#ifndef __linux__
        {"anon + sceKernelMprotect RX", ANON, SCE_MPROTECT, RX},
        {"flexible + sceKernelMprotect RX", FLEXIBLE, SCE_MPROTECT, RX},
        {"direct + sceKernelMprotect RX", DIRECT, SCE_MPROTECT, RX},
        {"direct + mprotect RX", DIRECT, MPROTECT, RX},
        {"direct + sceKernelMprotect RWX", DIRECT, SCE_MPROTECT, RWX},
        {"anon + sceKernelMprotect RWX", ANON, SCE_MPROTECT, RWX},
#endif
        {"anon + mprotect RWX", ANON, MPROTECT, RWX},
        {"anon mapped RWX at once", ANON_EXEC, NONE, RWX},
    };
    for (size_t i = 0; i < sizeof methods / sizeof methods[0]; ++i)
    {
        char name[64];
        snprintf(name, sizeof name, "2 exec: %s", methods[i].name);
        if (step_begin(name)) try_method(&methods[i]);
    }
#ifndef __linux__
    RUN("2 exec: JIT shared memory", step_jit);
#endif
    RUN("2 exec: callbacks", step_callbacks);
}

// ---- unwinder facts

struct phdr_info { uint64_t base; const char *name; const void *headers; uint16_t count; uint64_t adds, subs; size_t module; void *tls; };
static int on_module(struct phdr_info *info, size_t size, void *argument)
{
    int *number = argument;
    if (*number < 4) out("INFO  #%d '%s' at %#llx, %u headers, TLS module %zu data %p", *number, info->name ? info->name : "",
                         (unsigned long long)info->base, info->count, size >= sizeof *info ? info->module : 0,
                         size >= sizeof *info ? info->tls : NULL);
    ++*number;
    return 0;
}

void step_unwind(void)
{
    int (*iterate)(int (*)(struct phdr_info *, size_t, void *), void *);
    *(void **)&iterate = find_symbol("dl_iterate_phdr");
    out("INFO dl_iterate_phdr: %s; this program is at %p", iterate ? "exists" : "not found", (void *)(uintptr_t)step_unwind);
    if (iterate)
    {
        int number = 0;
        iterate(on_module, &number);
        out("INFO it lists %d modules", number);
    }
#ifndef __linux__
    static struct { uint64_t size; char name[256]; void *header, *frames; uint64_t frames_size; void *start; uint64_t length; } info;
    const void *asked[2] = {(const void *)(uintptr_t)step_unwind, good_image};
    for (int i = 0; i < 2; ++i)
    {
        if (!asked[i]) continue;
        memset(&info, 0, sizeof info);
        info.size = sizeof info;
        const int32_t status = sceKernelGetModuleInfoForUnwind(asked[i], 1, &info);
        info.name[255] = 0;
        out("INFO sceKernelGetModuleInfoForUnwind(%s): 0x%08x '%s' eh_frame_hdr %p", i ? "our code memory" : "this program",
            (unsigned)status, info.name, info.header);
    }
#endif
}

// ---- how much can be mapped

void step_map_sizes(void)
{
    static const size_t sizes[] = {256, 512, 1024, 2048, 3072, 4096};
#ifndef __linux__
    size_t configured = 0, available = 0;
    int64_t where = 0;
    (void)sceKernelConfiguredFlexibleMemorySize(&configured);
    out("INFO flexible memory: %zu MB configured, %zu MB free", configured / MB, flexible_free() / MB);
    const int32_t status = sceKernelAvailableDirectMemorySize(0, sceKernelGetDirectMemorySize(), 0x10000, &where, &available);
    out("INFO direct memory: %lld MB in all, largest free piece %zu MB (0x%08x)", (long long)(sceKernelGetDirectMemorySize() / (int64_t)MB),
        available / MB, (unsigned)status);
#endif
    for (int kind = 0; kind < 2; ++kind)
        for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; ++i)
        {
            void *p = mmap(NULL, sizes[i] * MB, kind ? PROT_NONE : PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
            const int error = errno;
            if (p == MAP_FAILED) out("INFO mmap %s %zu MB: refused, errno %d (%s)", kind ? "no access" : "RW", sizes[i], error, strerror(error));
            else
            {
                out("INFO mmap %s %zu MB: ok at %p (nothing written)", kind ? "no access" : "RW", sizes[i], p);
                munmap(p, sizes[i] * MB);
            }
        }
#ifndef __linux__
    for (size_t i = 2; i < sizeof sizes / sizeof sizes[0]; ++i)
    {
        void *p = NULL;
        const int32_t reserved = sceKernelReserveVirtualRange(&p, sizes[i] * MB, 0, 0x10000);
        out("INFO reserve %zu MB of addresses: 0x%08x at %p", sizes[i], (unsigned)reserved, p);
        if (!reserved) sceKernelMunmap(p, sizes[i] * MB);
    }
#endif
}

// ---- last, because it faults on purpose

static void rewrite_fs(void)
{
    uint64_t base;
    __asm__ volatile(".byte 0xf3,0x48,0x0f,0xae,0xc0\n" // rdfsbase %%rax
                     ".byte 0xf3,0x48,0x0f,0xae,0xd0"   // wrfsbase %%rax
                     : "=a"(base));
}

void step_write_text(void)
{
    uint64_t value = 0;
    int bad = guarded((const void *)(uintptr_t)load_byte, 8, 0, &value);
    result(bad, "a read of address 8 faults and is caught (signal %d, address %p)", fault_signal, fault_address);
    bad = guarded((const void *)(uintptr_t)load_byte, (uint64_t)(uintptr_t)step_write_text, 0, &value);
    out("INFO the program's own code is %s", bad ? "not readable" : "readable");
    if (good_image && !good_writable)
    {
        bad = try_write(good_image, 0);
        out("INFO a write to an RX page %s", bad ? "faults and is caught" : "is allowed");
    }
    // Would make changing %fs almost free. Writes back the value it has.
    bad = guarded((const void *)(uintptr_t)rewrite_fs, 0, 0, &value);
    out("INFO rdfsbase and wrfsbase %s", bad ? "fault: not allowed" : "work");
}
