/* Thread creation and join: return values, joining oneself, and many short
 * threads in a row, which would expose a descriptor freed too early.
 */

#include "common.h"

#define ROUNDS 200
#define BATCH 32

static void *echo(void *arg)
{
    return arg;
}

static void *join_self(void *arg)
{
    (void) arg;
    return (void *) (long) muthread_join(muthread_self(), NULL);
}

/* The scheduling parameters must be in place, and queryable, as soon as
 * muthread_create returns. SCHED_BATCH needs no privilege, but only native
 * mode accepts it as a thread attribute (glibc allows only SCHED_OTHER,
 * SCHED_FIFO and SCHED_RR there).
 */
#if !defined(MUTHREAD_HOSTED) && !defined(MUTHREAD_USE_PTHREAD)
static void *pause_briefly(void *arg)
{
    musleep_ns(10000000);
    return arg;
}
#endif

static void test_explicit_sched(void)
{
#if !defined(MUTHREAD_HOSTED) && !defined(MUTHREAD_USE_PTHREAD)
    muthread_attr_t attr;
    struct sched_param p = {.sched_priority = 0};
    muthread_attr_init(&attr);
    muthread_attr_setinheritsched(&attr, MUTHREAD_EXPLICIT_SCHED);
    CHECK_EQ(muthread_attr_setschedpolicy(&attr, SCHED_BATCH), 0);
    muthread_attr_setschedparam(&attr, &p);
    for (int i = 0; i < 50; i++) {
        muthread_t t;
        int policy = -1;
        int r = muthread_create(&t, &attr, pause_briefly, NULL);
        CHECK_EQ(r, 0);
        if (r)
            break;
        CHECK_EQ(muthread_getschedparam(t, &policy, &p), 0);
        CHECK_EQ(policy, SCHED_BATCH);
        muthread_join(t, NULL);
    }
#endif
}

static void test_stack_size(void)
{
    muthread_attr_t attr;
    muthread_attr_init(&attr);
    CHECK_EQ(muthread_attr_setstacksize(&attr, 1024), EINVAL);
    CHECK_EQ(muthread_attr_setstacksize(&attr, 1 << 20), 0);
    muthread_t t;
    void *ret = NULL;
    CHECK_EQ(muthread_create(&t, &attr, echo, (void *) 7), 0);
    muthread_join(t, &ret);
    CHECK_EQ((long) ret, 7);
}

int main(void)
{
    muthread_t t[BATCH];
    for (int r = 0; r < ROUNDS; r++) {
        for (long i = 0; i < BATCH; i++)
            CHECK_EQ(muthread_create(&t[i], NULL, echo, (void *) (i + 1)), 0);
        for (long i = 0; i < BATCH; i++) {
            void *ret = NULL;
            CHECK_EQ(muthread_join(t[i], &ret), 0);
            CHECK_EQ((long) ret, i + 1);
        }
    }

    muthread_t s;
    void *ret = NULL;
    CHECK_EQ(muthread_create(&s, NULL, join_self, NULL), 0);
    muthread_join(s, &ret);
    CHECK_EQ((long) ret, EDEADLK);

    test_explicit_sched();
    test_stack_size();

    muprint("  %d threads created and joined\n", ROUNDS * BATCH + 52);
    return report("test-join");
}
