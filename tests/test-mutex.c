/* Semantics of the three mutex types, as POSIX specifies them for
 * pthread_mutex_lock, pthread_mutex_trylock and pthread_mutex_unlock.
 */

#include "common.h"

static muthread_mutex_t m;

static void *try_from_other(void *arg)
{
    (void) arg;
    return (void *) (long) muthread_mutex_trylock(&m);
}

static void *unlock_from_other(void *arg)
{
    (void) arg;
    return (void *) (long) muthread_mutex_unlock(&m);
}

static long run(void *(*fn)(void *))
{
    muthread_t t;
    void *ret = NULL;
    if (muthread_create(&t, NULL, fn, NULL))
        return -1;
    muthread_join(t, &ret);
    return (long) ret;
}

static void init(int type, int protocol)
{
    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    CHECK_EQ(muthread_mutexattr_settype(&a, type), 0);
    CHECK_EQ(muthread_mutexattr_setprotocol(&a, protocol), 0);
    CHECK_EQ(muthread_mutex_init(&m, &a), 0);
}

static void test_normal(int protocol)
{
    init(MUTHREAD_MUTEX_NORMAL, protocol);
    CHECK_EQ(muthread_mutex_trylock(&m), 0);
    CHECK_EQ(run(try_from_other), EBUSY);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(run(try_from_other), 0); /* the other thread exits holding it */
}

static void test_errorcheck(int protocol)
{
    init(MUTHREAD_MUTEX_ERRORCHECK, protocol);
    CHECK_EQ(muthread_mutex_unlock(&m), EPERM); /* not locked */
    CHECK_EQ(muthread_mutex_lock(&m), 0);
    CHECK_EQ(muthread_mutex_lock(&m), EDEADLK);
    /* POSIX requires EBUSY even for the owner. glibc 2.39 returns EDEADLK
     * for a priority-inheritance mutex (nptl/pthread_mutex_trylock.c).
     */
#if defined(MUTHREAD_USE_PTHREAD)
    if (protocol == MUTHREAD_PRIO_INHERIT)
        CHECK_EQ(muthread_mutex_trylock(&m), EDEADLK);
    else
#endif
        CHECK_EQ(muthread_mutex_trylock(&m), EBUSY);
    CHECK_EQ(run(try_from_other), EBUSY); /* must not block */
    CHECK_EQ(run(unlock_from_other), EPERM);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(muthread_mutex_unlock(&m), EPERM);
}

static void test_recursive(int protocol)
{
    init(MUTHREAD_MUTEX_RECURSIVE, protocol);
    CHECK_EQ(muthread_mutex_lock(&m), 0);
    CHECK_EQ(muthread_mutex_lock(&m), 0);
    CHECK_EQ(muthread_mutex_trylock(&m), 0);
    CHECK_EQ(run(try_from_other), EBUSY);
    CHECK_EQ(run(unlock_from_other), EPERM);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(run(try_from_other), EBUSY); /* still held once */
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(muthread_mutex_unlock(&m), EPERM);
    CHECK_EQ(muthread_mutex_trylock(&m), 0);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
}

int main(void)
{
    const int protocols[] = {MUTHREAD_PRIO_NONE, MUTHREAD_PRIO_INHERIT};
    for (int i = 0; i < 2; i++) {
        test_normal(protocols[i]);
        test_errorcheck(protocols[i]);
        test_recursive(protocols[i]);
    }
    return report("test-mutex");
}
