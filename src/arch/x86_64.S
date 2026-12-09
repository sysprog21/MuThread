/* Program entry point and clone(2) trampoline for x86-64 Linux. */

#include <asm/unistd.h>

    .text

/* The kernel enters with %rsp pointing at argc, followed by argv[] and
 * envp[]. Pass that address to mu_start(), which never returns.
 */
    .global _start
    .type _start, @function
_start:
    xor     %ebp, %ebp
    mov     %rsp, %rdi
    and     $-16, %rsp
    call    mu_start
    hlt
    .size _start, . - _start

/* long mu_clone(unsigned long flags, void *stack_top, uint32_t *ptid,
 *               uint32_t *ctid, void *tls, void (*fn)(void *), void *arg)
 *
 * x86-64 orders the clone(2) arguments as flags, newsp, parent_tid,
 * child_tid, tls. The child starts on the new stack, where fn and arg were
 * stored, and calls fn(arg), which must not return.
 */
    .global mu_clone
    .type mu_clone, @function
mu_clone:
    mov     8(%rsp), %rax           /* arg (7th argument, on the stack) */
    sub     $16, %rsi
    mov     %r9, 0(%rsi)            /* fn */
    mov     %rax, 8(%rsi)           /* arg */
    mov     %rcx, %r10              /* child_tid */
    mov     $__NR_clone, %eax
    syscall
    test    %rax, %rax
    jz      1f
    ret                             /* parent: child TID or -errno */
1:
    xor     %ebp, %ebp
    pop     %rax                    /* fn */
    pop     %rdi                    /* arg */
    call    *%rax
    mov     $__NR_exit, %eax        /* not reached: fn exits the thread */
    xor     %edi, %edi
    syscall
    hlt
    .size mu_clone, . - mu_clone

    .section .note.GNU-stack, "", @progbits
