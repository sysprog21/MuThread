/* Mutual exclusion under contention: several threads increment a shared
 * counter, each increment protected by the mutex. Any lost update means the
 * mutex failed to exclude.
 */

#include "common.h"

#define THREADS 8
#define ITERS 200000

static muthread_mutex_t m;
static long counter;

static int iters;

static void *worker(void *arg)
{
    int depth = (int) (long) arg;
    for (int i = 0; i < iters; i++) {
        for (int d = 0; d < depth; d++)
            muthread_mutex_lock(&m);
        counter++;
        for (int d = 0; d < depth; d++)
            muthread_mutex_unlock(&m);
    }
    return NULL;
}

static void run(const char *name, int type, int protocol)
{
    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    muthread_mutexattr_settype(&a, type);
    muthread_mutexattr_setprotocol(&a, protocol);
    CHECK_EQ(muthread_mutex_init(&m, &a), 0);

    /* The PI futex slow path goes through the kernel's rt_mutex on every
     * contended hand-over, so use fewer iterations there.
     */
    iters = protocol == MUTHREAD_PRIO_INHERIT ? ITERS / 10 : ITERS;
    counter = 0;
    muthread_t t[THREADS];
    long depth = type == MUTHREAD_MUTEX_RECURSIVE ? 2 : 1;
    uint64_t start = mutime_ns();
    for (int i = 0; i < THREADS; i++)
        CHECK_EQ(muthread_create(&t[i], NULL, worker, (void *) depth), 0);
    for (int i = 0; i < THREADS; i++)
        muthread_join(t[i], NULL);
    CHECK_EQ(counter, (long) THREADS * iters);
    muprint("  %s: %lu us\n", name,
            (unsigned long) ((mutime_ns() - start) / 1000));
}

int main(void)
{
    run("normal", MUTHREAD_MUTEX_NORMAL, MUTHREAD_PRIO_NONE);
    run("errorcheck", MUTHREAD_MUTEX_ERRORCHECK, MUTHREAD_PRIO_NONE);
    run("recursive", MUTHREAD_MUTEX_RECURSIVE, MUTHREAD_PRIO_NONE);
    run("normal + inherit", MUTHREAD_MUTEX_NORMAL, MUTHREAD_PRIO_INHERIT);
    run("recursive + inherit", MUTHREAD_MUTEX_RECURSIVE, MUTHREAD_PRIO_INHERIT);
    return report("test-counter");
}
