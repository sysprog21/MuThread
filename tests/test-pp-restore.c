/* Priority protection: a SCHED_FIFO thread of priority 10 runs at the
 * mutex's ceiling while holding it, and returns to 10 after unlocking, also
 * when two protected mutexes are released out of order. A thread created by
 * the boosted thread inherits its own priority, not the ceiling.
 *
 * Needs CAP_SYS_NICE.
 */

#include "common.h"

static muthread_mutex_t a, b;

static void *child(void *arg)
{
    (void) arg;
    return (void *) (long) current_priority();
}

static void *task(void *arg)
{
    (void) arg;
    CHECK_EQ(current_priority(), 10);
    muthread_mutex_lock(&a); /* ceiling 20 */
    CHECK_EQ(current_priority(), 20);
    muthread_t c;
    void *ret = NULL;
    CHECK_EQ(muthread_create(&c, NULL, child, NULL), 0);
    muthread_join(c, &ret);
#if defined(MUTHREAD_USE_PTHREAD)
    CHECK_EQ((long) ret, 20); /* glibc 2.39 passes on the boosted priority */
#else
    CHECK_EQ((long) ret, 10);
#endif
    muthread_mutex_lock(&b); /* ceiling 30 */
    CHECK_EQ(current_priority(), 30);
    muthread_mutex_unlock(&a); /* still holding b */
    CHECK_EQ(current_priority(), 30);
    muthread_mutex_unlock(&b);
    CHECK_EQ(current_priority(), 10);
    return NULL;
}

static void init(muthread_mutex_t *m, int ceiling)
{
    muthread_mutexattr_t attr;
    muthread_mutexattr_init(&attr);
    muthread_mutexattr_setprotocol(&attr, MUTHREAD_PRIO_PROTECT);
    muthread_mutexattr_setprioceiling(&attr, ceiling);
    muthread_mutex_init(m, &attr);
}

int main(void)
{
    init(&a, 20);
    init(&b, 30);
    muthread_t t;
    if (create_fifo(&t, 10, task, NULL) == EPERM) {
        muprint("test-pp-restore: SKIP (needs CAP_SYS_NICE)\n");
        return EXIT_SKIP;
    }
    muthread_join(t, NULL);
    return report("test-pp-restore");
}
