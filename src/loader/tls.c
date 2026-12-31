// SPDX-License-Identifier: GPL-3.0-or-later
/* The program reaches its thread variables at fixed distances below the thread
 * pointer (%fs-0xfca0 .. %fs). This block is the loader's ONLY thread-local
 * object, so on Linux the linker puts it exactly there in every thread and %fs
 * never has to be switched. No other loader file may use _Thread_local.
 *
 *   low                                                        high
 *   | GUEST_TLS_EXTRA (S) | 16 bytes: thread pointer slot | program's 0xfca0 | %fs base
 *
 * On the PS5 static TLS is not next to the %fs base. There S is not 0, and
 * guest_thread_enter() must move the %fs base once per thread to a place inside
 * this block before it fills the slot. */
#include "loader.h"

#define BLOCK (GUEST_TLS_SIZE + 16u + GUEST_TLS_EXTRA)
_Static_assert(GUEST_TLS_EXTRA % 16 == 0, "the block must end at the thread pointer");
_Thread_local unsigned char g_guest_tls[BLOCK] __attribute__((aligned(16), used));

/* Every thread calls this before it runs any code of the program; calling it
 * again is harmless. The one place for per-thread set-up. */
void guest_thread_enter(void) {
  uintptr_t tp;
  __asm__("mov %%fs:0, %0" : "=r"(tp));
  *(uintptr_t*)(tp + GUEST_TP_SLOT) = tp;
}

void tls_check(void) {
  uintptr_t tp;
  __asm__("mov %%fs:0, %0" : "=r"(tp));
  if ((uintptr_t)g_guest_tls != tp - BLOCK)
    ldr_die("TLS block is at %p, but the program needs it at %#lx (thread pointer - %#x). "
            "Something else in the loader uses thread-local storage.",
            (void*)g_guest_tls, (unsigned long)(tp - BLOCK), BLOCK);
}

void tls_check_image(const image* im) {
  for (int i = 0; i < im->phnum; ++i) {
    const Elf64_Phdr* p = &im->phdr[i];
    if (p->p_type != PT_TLS || !p->p_memsz) continue;
    if (im != &g_images[0]) ldr_die("%s has its own TLS segment; only the program may have one", im->name);
    if (p->p_filesz) ldr_die("%s: TLS has %#lx initialised bytes; only zero-filled TLS is supported",
                             im->name, (unsigned long)p->p_filesz);
    uint64_t size = (p->p_memsz + p->p_align - 1) & ~(p->p_align - 1);
    if (p->p_align > 16 || size > GUEST_TLS_SIZE)
      ldr_die("%s: TLS size %#lx align %#lx does not fit the loader's block of %#x bytes; "
              "rebuild the loader with a matching GUEST_TLS_SIZE",
              im->name, (unsigned long)p->p_memsz, (unsigned long)p->p_align, GUEST_TLS_SIZE);
    ldr_log("TLS of %s: %#lx bytes, block at thread pointer - %#x", im->name,
            (unsigned long)p->p_memsz, GUEST_TLS_SIZE);
  }
}
