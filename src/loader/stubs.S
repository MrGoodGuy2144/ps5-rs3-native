// SPDX-License-Identifier: GPL-3.0-or-later
/* One small stub per import. The stub pushes its number; the common part saves
 * every argument register, asks slot_hook() for the real function and jumps to
 * it, so stack arguments, varargs and setjmp all behave as in a direct call.
 * slot_hook is built without vector instructions, so xmm registers stay as is. */
  .text
  .globl ldr_stubs
  .balign 16
ldr_stubs:
  .set i, 0
  .rept 2048                 /* MAX_SLOTS */
  .balign 16
  pushq $i
  jmp stub_common
  .set i, i+1
  .endr

stub_common:
  .cfi_startproc
  .cfi_def_cfa_offset 16
  push %rax
  push %rdi
  push %rsi
  push %rdx
  push %rcx
  push %r8
  push %r9
  push %r10
  .cfi_adjust_cfa_offset 64
  mov 64(%rsp), %edi         /* stub number */
  mov 72(%rsp), %rsi         /* return address = the caller */
  call slot_hook             /* 9 pushes + return address: rsp is 16-aligned here */
  mov %rax, %r11             /* r11 is free at any function entry */
  pop %r10
  pop %r9
  pop %r8
  pop %rcx
  pop %rdx
  pop %rsi
  pop %rdi
  pop %rax
  lea 8(%rsp), %rsp
  .cfi_adjust_cfa_offset -72
  jmp *%r11
  .cfi_endproc

/* void enter_program(void* entry, void* stack): like the kernel does it */
  .globl enter_program
enter_program:
  mov %rsi, %rsp
  xor %edx, %edx             /* no rtld_fini */
  xor %ebp, %ebp
  jmp *%rdi
  .section .note.GNU-stack,"",@progbits
