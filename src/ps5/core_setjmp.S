// SPDX-License-Identifier: GPL-3.0-or-later
/* _setjmp/_longjmp for the program: its jmp_buf has room for 8 registers, then a
 * flag "signal mask saved" (0). The import stub jumps here, so the return address
 * and stack are the program's own. */
  .text
  .globl ps5__setjmp
ps5__setjmp:
  mov %rbx, 0(%rdi)
  mov %rbp, 8(%rdi)
  mov %r12, 16(%rdi)
  mov %r13, 24(%rdi)
  mov %r14, 32(%rdi)
  mov %r15, 40(%rdi)
  lea 8(%rsp), %rdx
  mov %rdx, 48(%rdi)
  mov (%rsp), %rdx
  mov %rdx, 56(%rdi)
  movl $0, 64(%rdi)
  xor %eax, %eax
  ret

  .globl ps5__longjmp
  .globl ps5___longjmp_chk
ps5__longjmp:
ps5___longjmp_chk:
  mov %esi, %eax
  test %eax, %eax
  jnz 1f
  inc %eax
1:
  mov 0(%rdi), %rbx
  mov 8(%rdi), %rbp
  mov 16(%rdi), %r12
  mov 24(%rdi), %r13
  mov 32(%rdi), %r14
  mov 40(%rdi), %r15
  mov 48(%rdi), %rsp
  jmp *56(%rdi)
  .section .note.GNU-stack,"",@progbits
