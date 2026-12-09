/* Scheduling parameters of threads. */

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
