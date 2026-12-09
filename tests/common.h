/* Helpers shared by the tests. Tests use only muthread.h so that they build in
 * native and hosted modes alike.
 */

#pragma once

#include <stdatomic.h>

#include "muthread.h"

#define EXIT_SKIP 77

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            muprint("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define CHECK_EQ(a, b)                                                    \
    do {                                                                  \
        long long a_ = (long long) (a), b_ = (long long) (b);             \
        if (a_ != b_) {                                                   \
            muprint("FAIL %s:%d: %s == %lld, expected %lld\n", __FILE__,  \
                    __LINE__, #a, a_, b_);                                \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static inline int report(const char *name)
{
    muprint("%s: %s\n", name, failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}

/* Create a SCHED_FIFO thread. Returns EPERM without the needed privilege. */
static inline int create_fifo(muthread_t *t, int priority, void *(*fn)(void *),
                              void *arg)
{
    muthread_attr_t attr;
    struct sched_param p = {.sched_priority = priority};
    muthread_attr_init(&attr);
    muthread_attr_setinheritsched(&attr, MUTHREAD_EXPLICIT_SCHED);
    muthread_attr_setschedpolicy(&attr, SCHED_FIFO);
    muthread_attr_setschedparam(&attr, &p);
    return muthread_create(t, &attr, fn, arg);
}

/* The calling thread's priority as the kernel sees it. */
static inline int current_priority(void)
{
    struct sched_param p;
    int policy;
    muthread_getschedparam(muthread_self(), &policy, &p);
    return p.sched_priority;
}
