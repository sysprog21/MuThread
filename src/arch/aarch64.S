/* Program entry point and clone(2) trampoline for arm64 Linux. */

#include <asm/unistd.h>

    .text

/* The kernel enters with sp pointing at argc, followed by argv[] and envp[].
 * Pass that address to mu_start(), which never returns.
 */
    .global _start
    .type _start, %function
_start:
    mov     x29, #0
    mov     x30, #0
    mov     x0, sp
    bl      mu_start
    brk     #0
    .size _start, . - _start

/* long mu_clone(unsigned long flags, void *stack_top, uint32_t *ptid,
 *               uint32_t *ctid, void *tls, void (*fn)(void *), void *arg)
 *
 * arm64 selects CONFIG_CLONE_BACKWARDS, so clone(2) takes flags, newsp,
 * parent_tid, tls, child_tid: the last two are swapped relative to the C
 * prototype. The child starts on the new stack, where fn and arg were
 * stored, and calls fn(arg), which must not return.
 */
    .global mu_clone
    .type mu_clone, %function
mu_clone:
    stp     x5, x6, [x1, #-16]!     /* fn, arg on the child's stack */
    mov     x7, x3
    mov     x3, x4                  /* tls */
    mov     x4, x7                  /* child_tid */
    mov     x8, #__NR_clone
    svc     #0
    cbz     x0, 1f
    ret                             /* parent: child TID or -errno */
1:
    ldp     x5, x0, [sp], #16       /* fn, arg */
    mov     x29, #0
    mov     x30, #0
    blr     x5
    mov     x8, #__NR_exit          /* not reached: fn exits the thread */
    mov     x0, #0
    svc     #0
    brk     #0
    .size mu_clone, . - mu_clone

    .section .note.GNU-stack, "", %progbits
