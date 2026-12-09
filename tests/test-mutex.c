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

static void init(int type)
{
    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    CHECK_EQ(muthread_mutexattr_settype(&a, type), 0);
    CHECK_EQ(muthread_mutex_init(&m, &a), 0);
}

static void test_normal(void)
{
    init(MUTHREAD_MUTEX_NORMAL);
    CHECK_EQ(muthread_mutex_trylock(&m), 0);
    CHECK_EQ(run(try_from_other), EBUSY);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(run(try_from_other), 0); /* the other thread exits holding it */
}

static void test_errorcheck(void)
{
    init(MUTHREAD_MUTEX_ERRORCHECK);
    CHECK_EQ(muthread_mutex_unlock(&m), EPERM); /* not locked */
    CHECK_EQ(muthread_mutex_lock(&m), 0);
    CHECK_EQ(muthread_mutex_lock(&m), EDEADLK);
    CHECK_EQ(muthread_mutex_trylock(&m), EBUSY); /* POSIX: even for the owner */
    CHECK_EQ(run(try_from_other), EBUSY); /* must not block */
    CHECK_EQ(run(unlock_from_other), EPERM);
    CHECK_EQ(muthread_mutex_unlock(&m), 0);
    CHECK_EQ(muthread_mutex_unlock(&m), EPERM);
}

static void test_recursive(void)
{
    init(MUTHREAD_MUTEX_RECURSIVE);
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
    test_normal();
    test_errorcheck();
    test_recursive();
    return report("test-mutex");
}
