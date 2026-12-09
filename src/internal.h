/* Definitions shared by the MuThread implementation files. */

#pragma once

#include <asm/unistd.h>
#include <linux/futex.h>
#include <stdatomic.h>

#include "arch.h"
#include "muthread.h"

#define MU_PRIO_MAX 99

/* Thread descriptor. In native mode the thread pointer register points here,
 * so 'self' must stay the first member (x86-64 reads it as %fs:0).
 */
struct muthread {
    struct muthread *self;
    /* Set by the kernel through CLONE_PARENT_SETTID and cleared, with a futex
     * wake-up, through CLONE_CHILD_CLEARTID when the thread exits.
     */
    _Atomic uint32_t tid_futex;
    uint32_t tid; /* stable copy of the thread ID, set by the creator */
    void *(*fn)(void *);
    void *arg;
    void *retval;
    void *stack;
    size_t stack_size;
    _Atomic uint32_t done;       /* set with release order when fn returns */
};

static inline long mu_futex(_Atomic uint32_t *uaddr, int op, uint32_t val,
                            long val2, _Atomic uint32_t *uaddr2, uint32_t val3)
{
    return mu_syscall6(__NR_futex, (long) uaddr, op, val, val2, (long) uaddr2,
                       val3);
}

static inline uint32_t mu_gettid(void)
{
    return (uint32_t) mu_syscall0(__NR_gettid);
}
