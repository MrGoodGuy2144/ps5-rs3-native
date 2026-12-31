// The thread-local block and the small machine-code pieces, in assembly: the compiler turns every
// C thread-local into emulated TLS. SPDX-License-Identifier: GPL-3.0-or-later

// The size is 0x20 + 0xfca0 + 0x40, a multiple of 0x40, so no alignment up to that moves the block.
__asm__(".section .tbss.rs3n,\"awT\",@nobits\n"
        ".balign 16\n"
        ".globl rs3n_tls\n .hidden rs3n_tls\n .type rs3n_tls,@tls_object\n .size rs3n_tls,0xfd00\n"
        "rs3n_tls: .zero 0xfd00\n"

        ".text\n .globl tls_block\n .type tls_block,@function\n"
        "tls_block:\n"
        "  movq %fs:0, %rax\n"
        "  leaq rs3n_tls@tpoff(%rax), %rax\n"
        "  ret\n"

        // guard_enter(code, a, b, result): calls code(a, b). guard_recover, called by the fault
        // handler, makes guard_enter return -1.
        ".globl guard_enter\n .type guard_enter,@function\n"
        "guard_enter:\n"
        "  pushq %rbp\n pushq %rbx\n pushq %r12\n pushq %r13\n pushq %r14\n pushq %r15\n pushq %rcx\n"
        "  movq %rsp, guard_stack(%rip)\n"
        "  movq %rdi, %rax\n movq %rsi, %rdi\n movq %rdx, %rsi\n"
        "  callq *%rax\n"
        "  movq $0, guard_stack(%rip)\n"
        "  popq %rcx\n movq %rax, (%rcx)\n xorl %eax, %eax\n"
        "1: popq %r15\n popq %r14\n popq %r13\n popq %r12\n popq %rbx\n popq %rbp\n ret\n"
        ".globl guard_recover\n .type guard_recover,@function\n"
        "guard_recover:\n"
        "  movq guard_stack(%rip), %rsp\n"
        "  movq $0, guard_stack(%rip)\n"
        "  cld\n popq %rcx\n movl $-1, %eax\n jmp 1b\n"

        // Code to copy. In .rodata because the console may not let a program read its own .text.
        ".section .rodata\n"
        ".globl code_add\n code_add: leal 0x1234(%rdi), %eax\n ret\n .globl code_add_end\n code_add_end:\n"
        ".globl code_slot\n code_slot: movq %fs:-0xfca8, %rax\n ret\n .globl code_slot_end\n code_slot_end:\n"
        ".globl code_guest\n code_guest: pushq %rbx\n subq $16, %rsp\n"
        "  movq %fs:0x28, %rax\n movq %rax, 8(%rsp)\n"
        "  callq *%rsi\n addq %fs:-0x1c48, %rax\n"
        "  movq 8(%rsp), %rcx\n cmpq %fs:0x28, %rcx\n je 2f\n ud2\n"
        "2: addq $16, %rsp\n popq %rbx\n ret\n .globl code_guest_end\n code_guest_end:\n"
        ".globl code_call\n code_call: subq $8, %rsp\n callq *%rsi\n addq $8, %rsp\n ret\n"
        ".globl code_call_end\n code_call_end:\n"
        ".text\n");

__attribute__((visibility("hidden"))) void *guard_stack;
