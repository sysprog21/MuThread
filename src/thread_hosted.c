/* Hosted threads: the C library's pthread_create provides the threads, so
 * that sanitizers can observe them, while MuThread's own mutexes and
 * condition variables are used for synchronization.
 */

#include <pthread.h>
#include <stdlib.h>

#include "internal.h"

#define DEFAULT_STACK_SIZE (256 * 1024)

static _Thread_local struct muthread *current;

/* Threads not created by MuThread (the main thread, or threads created with
 * pthread_create directly) get a descriptor on first use, freed by a
 * thread-specific data destructor when they exit.
 */
static pthread_key_t foreign_key;
static pthread_once_t foreign_once = PTHREAD_ONCE_INIT;

static void foreign_init(void)
{
    pthread_key_create(&foreign_key, free);
}

static struct muthread *describe_current(void)
{
    struct muthread *t = calloc(1, sizeof(*t));
    if (!t)
        abort();
    t->self = t;
    t->tid = mu_gettid();
    mu_sched_load(t);
    pthread_once(&foreign_once, foreign_init);
    pthread_setspecific(foreign_key, t);
    return t;
}

muthread_t muthread_self(void)
{
    if (!current)
        current = describe_current();
    return current;
}

int muthread_attr_init(muthread_attr_t *attr)
{
    attr->stack_size = DEFAULT_STACK_SIZE;
    attr->inherit = MUTHREAD_INHERIT_SCHED;
    attr->policy = 0;
    attr->priority = 0;
    return 0;
}

int muthread_attr_setstacksize(muthread_attr_t *attr, size_t size)
{
    if (size < 16384)
        return EINVAL;
    attr->stack_size = size;
    return 0;
}

int muthread_attr_setschedpolicy(muthread_attr_t *attr, int policy)
{
    /* pthread_attr_setschedpolicy in glibc accepts these three only. */
    if (policy != SCHED_OTHER && policy != SCHED_FIFO && policy != SCHED_RR)
        return EINVAL;
    attr->policy = policy;
    return 0;
}

int muthread_attr_setschedparam(muthread_attr_t *attr,
                                const struct sched_param *param)
{
    if (param->sched_priority < 0 || param->sched_priority > MU_PRIO_MAX)
        return EINVAL;
    attr->priority = param->sched_priority;
    return 0;
}

int muthread_attr_setinheritsched(muthread_attr_t *attr, int inherit)
{
    if (inherit != MUTHREAD_INHERIT_SCHED && inherit != MUTHREAD_EXPLICIT_SCHED)
        return EINVAL;
    attr->inherit = inherit;
    return 0;
}

static void *entry(void *arg)
{
    struct muthread *t = arg;
    current = t;
    t->tid = mu_gettid();
    mu_sched_load(t);
    /* Let muthread_create return only once the TID is known, so that
     * muthread_getschedparam works on the new thread right away.
     */
    atomic_store_explicit(&t->start_gate, 1, memory_order_release);
    mu_futex(&t->start_gate, FUTEX_WAKE_PRIVATE, 1, 0, NULL, 0);
    t->retval = t->fn(t->arg);
    return NULL;
}

int muthread_create(muthread_t *thread,
                    const muthread_attr_t *attr,
                    void *(*fn)(void *),
                    void *arg)
{
    muthread_attr_t def;
    if (!attr) {
        muthread_attr_init(&def);
        attr = &def;
    }
    struct muthread *t = calloc(1, sizeof(*t));
    pthread_t *pt = malloc(sizeof(*pt));
    if (!t || !pt) {
        free(t);
        free(pt);
        return EAGAIN;
    }
    t->self = t;
    t->fn = fn;
    t->arg = arg;
    t->hosted = pt;

    /* Explicit parameters as requested; a creator boosted by a
     * priority-protected mutex passes on its own priority, not the ceiling.
     */
    struct muthread *self = muthread_self();
    int policy = attr->policy, priority = attr->priority;
    bool set = attr->inherit == MUTHREAD_EXPLICIT_SCHED;
    if (!set && self->pp_max > self->base_priority) {
        set = true;
        policy = self->policy;
        priority = self->base_priority;
    }

    pthread_attr_t pa;
    pthread_attr_init(&pa);
    int r = pthread_attr_setstacksize(&pa, attr->stack_size);
    if (!r && set) {
        struct sched_param p = {.sched_priority = priority};
        r = pthread_attr_setinheritsched(&pa, PTHREAD_EXPLICIT_SCHED);
        if (!r)
            r = pthread_attr_setschedpolicy(&pa, policy);
        if (!r)
            r = pthread_attr_setschedparam(&pa, &p);
    }
    *thread = t;
    if (!r)
        r = pthread_create(pt, &pa, entry, t);
    pthread_attr_destroy(&pa);
    if (r) {
        free(t);
        free(pt);
        return r;
    }
    while (atomic_load_explicit(&t->start_gate, memory_order_acquire) == 0)
        mu_futex(&t->start_gate, FUTEX_WAIT_PRIVATE, 0, 0, NULL, 0);
    return 0;
}

int muthread_join(muthread_t thread, void **retval)
{
    if (thread == muthread_self())
        return EDEADLK;
    int r = pthread_join(*(pthread_t *) thread->hosted, NULL);
    if (r)
        return r;
    if (retval)
        *retval = thread->retval;
    free(thread->hosted);
    free(thread);
    return 0;
}
