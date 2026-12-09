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
    uint32_t tid; /* stable copy, set by the creator; used by the PI futex */
    void *(*fn)(void *);
    void *arg;
    void *retval;
    void *stack;
    size_t stack_size;
    _Atomic uint32_t done;       /* set with release order when fn returns */
    _Atomic uint32_t start_gate; /* 0 until the creator releases the thread */
    int start_abort;             /* the creator failed to set the scheduler */
    int policy;
    int base_priority;
    /* Priority protection: number of held mutexes per ceiling, and the
     * highest ceiling currently held.
     */
    int pp_max;
    uint16_t pp_count[MU_PRIO_MAX + 1];
    void *hosted; /* pthread_t of the underlying thread in hosted mode */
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

static inline bool mu_policy_is_rt(int policy)
{
    return policy == SCHED_FIFO || policy == SCHED_RR;
}

/* Read the scheduling policy and priority of the calling thread into the
 * descriptor.
 */
void mu_sched_load(struct muthread *self);

/* Priority protection bookkeeping, see sched.c */
int mu_pp_raise(struct muthread *self, int ceiling);
void mu_pp_lower(struct muthread *self, int ceiling);
