/* Scheduling parameters and the priority protection (priority ceiling)
 * bookkeeping. A thread may hold several protected mutexes with different
 * ceilings and release them in any order, so the effective priority is the
 * highest ceiling still held, or the thread's own priority if that is higher.
 */

#include "internal.h"

void mu_sched_load(struct muthread *self)
{
    struct sched_param p = {0};
    long policy = mu_syscall1(__NR_sched_getscheduler, 0);
    self->policy = policy < 0 ? 0 : (int) (policy & 0xff); /* 0: SCHED_OTHER */
    if (mu_syscall2(__NR_sched_getparam, 0, &p) == 0)
        self->base_priority = p.sched_priority;
}

int muthread_getschedparam(muthread_t thread, int *policy,
                           struct sched_param *param)
{
    long r = mu_syscall1(__NR_sched_getscheduler, thread->tid);
    if (r < 0)
        return (int) -r;
    *policy = (int) (r & 0xff);
    r = mu_syscall2(__NR_sched_getparam, thread->tid, param);
    return r < 0 ? (int) -r : 0;
}

static int effective_priority(const struct muthread *self)
{
    return self->pp_max > self->base_priority ? self->pp_max
                                              : self->base_priority;
}

static int apply(struct muthread *self, int old_effective)
{
    int prio = effective_priority(self);
    if (prio == old_effective)
        return 0;
    struct sched_param p = {.sched_priority = prio};
    long r = mu_syscall3(__NR_sched_setscheduler, 0, self->policy, &p);
    return r < 0 ? (int) -r : 0;
}

int mu_pp_raise(struct muthread *self, int ceiling)
{
    /* A ceiling is a real-time priority; like glibc, refuse it for other
     * policies instead of silently not applying it. POSIX also makes locking
     * fail if the caller's priority exceeds the ceiling.
     */
    if (!mu_policy_is_rt(self->policy) || self->base_priority > ceiling)
        return EINVAL;
    if (self->pp_count[ceiling] == UINT16_MAX)
        return EAGAIN;
    int old = effective_priority(self);
    self->pp_count[ceiling]++;
    if (ceiling > self->pp_max)
        self->pp_max = ceiling;
    int r = apply(self, old);
    if (r) {
        mu_pp_lower(self, ceiling);
        return r;
    }
    return 0;
}

void mu_pp_lower(struct muthread *self, int ceiling)
{
    int old = effective_priority(self);
    if (--self->pp_count[ceiling] == 0 && ceiling == self->pp_max) {
        int p = ceiling - 1;
        while (p > 0 && self->pp_count[p] == 0)
            p--;
        self->pp_max = p;
    }
    (void) apply(self, old);
}
