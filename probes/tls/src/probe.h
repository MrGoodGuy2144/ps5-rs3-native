// RS3N TLS probe - shared declarations. SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#error "for the C files only"
#endif

#define GUEST_SIZE 0xfca0 // the Linux program's thread-local block; ends at the %fs base it runs with
#define HEAD_SIZE 0x40    // the console's own data at the real %fs base (its whole size on 8.40)
// Our block, directly below the pointer the console keeps at %fs:0:
// 0x20 bytes with the slot | the guest's 0xfca0 bytes | copy of the console's 0x40 bytes
#define BLOCK_SIZE (0x20 + GUEST_SIZE + HEAD_SIZE)
#define SLOT (-0xfca8)    // %fs:SLOT holds the new base itself

// %fs access exactly as the Linux program does it. OFFSET must be a constant.
#define FS_READ(offset) \
    __extension__({ uint64_t v_; __asm__ volatile("movq %%fs:%c1, %0" : "=r"(v_) : "i"(offset) : "memory"); v_; })
#define FS_WRITE(offset, value) \
    __asm__ volatile("movq %0, %%fs:%c1" : : "r"((uint64_t)(value)), "i"(offset) : "memory")

// block.c (assembly)
char *tls_block(void);        // the block's address in this thread, by the linker's TPOFF; not while shifted
extern const char code_add[], code_add_end[];     // eax = edi + 0x1234
extern const char code_call[], code_call_end[];   // return rsi(rdi)
extern const char code_slot[], code_slot_end[];   // rax = %fs:SLOT
extern const char code_guest[], code_guest_end[]; // a canary check around rsi(rdi) + %fs:-0x1c48
int guard_enter(const void *code, uint64_t a, uint64_t b, uint64_t *result); // -1 after a fault
_Noreturn void guard_recover(void);
extern void *guard_stack;

// log.c
extern char work_dir[64];
extern int pass_count, fail_count;
void log_open(void);
void out(const char *format, ...) __attribute__((format(printf, 1, 2)));
void result(int good, const char *format, ...) __attribute__((format(printf, 2, 3)));
int step_begin(const char *name); // 0: skip it, an earlier run ended inside it
void steps_done(void);
void show_notification(const char *text);

// util.c
uint64_t fs_base(void);        // by the system call; 0 if it failed
int set_fs_base(uint64_t base); // 0 = done
int safe_read(const void *address, void *data, size_t size); // 0, or -1 if not mapped
int is_mapped(const void *address, size_t size);
void catch_faults(void); // call once on the main thread
size_t mapped_after(const char *address, size_t limit); // bytes mapped from there on
int guarded(const void *code, uint64_t a, uint64_t b, uint64_t *value); // main thread only
extern volatile int fault_signal;
extern void *volatile fault_address;
uint64_t now_ns(void);
void sleep_ms(int ms);
size_t flexible_free(void);
void *find_symbol(const char *name);

// the steps
void step_facts(void), step_block(void), step_module(void), step_get_addr(void);
void step_threads_default(void), step_threads_8m(void), step_threads_sce(void), step_recreate(void);
void run_exec_steps(void);
void step_map_sizes(void), step_unwind(void), step_write_text(void);
void run_shift_steps(void), step_many_threads(void);
extern char *guest_code[2]; // code_slot and code_guest in executable memory, or NULL

uint64_t pattern(uint64_t seed, size_t index);
size_t block_wrong(const char *block, size_t size, uint64_t seed); // qwords that differ; seed 0 = zeros
void block_fill(char *block, size_t size, uint64_t seed);

enum kind { KIND_DEFAULT, KIND_256K, KIND_8M, KIND_SCE };
int thread_start(enum kind kind, void *thread, void *(*run)(void *), void *argument);
void thread_finish(enum kind kind, void *thread);

// cpp.cpp: a C++ thread_local with a destructor, and a guarded static
int cpp_touch(int value);
extern int cpp_destroyed;

#define RUN(name, function) do { if (step_begin(name)) function(); } while (0)

#ifndef __linux__
int32_t sceKernelMprotect(const void *address, size_t size, int protection);
int32_t sceKernelMunmap(void *address, size_t size);
int32_t sceKernelAllocateDirectMemory(int64_t start, int64_t end, size_t size, size_t align, int type, int64_t *physical);
int32_t sceKernelReleaseDirectMemory(int64_t start, size_t size);
int32_t sceKernelMapDirectMemory(void **address, size_t size, int protection, int flags, int64_t physical, size_t align);
int32_t sceKernelMapNamedFlexibleMemory(void **address, size_t size, int protection, int flags, const char *name);
int64_t sceKernelGetDirectMemorySize(void);
int32_t sceKernelAvailableDirectMemorySize(int64_t start, int64_t end, size_t align, int64_t *physical, size_t *size);
int32_t sceKernelAvailableFlexibleMemorySize(size_t *size);
int32_t sceKernelConfiguredFlexibleMemorySize(size_t *size);
int32_t sceKernelReserveVirtualRange(void **address, size_t size, int flags, size_t align);
int32_t sceKernelQueryMemoryProtection(void *address, void **start, void **end, uint32_t *protection);
int32_t sceKernelJitCreateSharedMemory(const char *name, size_t size, int protection, int *fd);
int32_t sceKernelJitMapSharedMemory(int fd, int protection, void **address);
int32_t sceKernelGetModuleInfoFromAddr(const void *address, int flags, void *info);
int32_t sceKernelGetModuleInfoForUnwind(const void *address, int flags, void *info);
int32_t sceKernelGetModuleList(int32_t *list, size_t room, size_t *count);
int32_t sceKernelDlsym(int32_t module, const char *name, void **address);
int32_t sceKernelSendNotificationRequest(uint32_t device, void *request, size_t size, int blocking);
int sceKernelDebugOutText(int channel, const char *text);
int sceSystemServiceHideSplashScreen(void);
int scePthreadCreate(void *thread, const void *attributes, void *(*run)(void *), void *argument, const char *name);
int scePthreadJoin(void *thread, void **value);
#endif
