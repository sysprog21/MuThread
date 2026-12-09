/* Broadcast on a condition variable whose mutex uses priority inheritance:
 * the kernel requeues the waiters onto the mutex, which then hands itself
 * over in priority order. Eight SCHED_FIFO waiters with priorities 10 to 80
 * must therefore leave muthread_cond_wait from the highest to the lowest.
 *
 * Needs CAP_SYS_NICE; run pinned to one CPU.
 */

#include "common.h"

#define WAITERS 8

static muthread_mutex_t m;
static muthread_cond_t c;
static int waiting, released, order[WAITERS], n_done;

static void *waiter(void *arg)
{
    int prio = (int) (long) arg;
    muthread_mutex_lock(&m);
    waiting++;
    while (!released)
        muthread_cond_wait(&c, &m);
    order[n_done++] = prio;
    muthread_mutex_unlock(&m);
    return NULL;
}

int main(void)
{
    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    muthread_mutexattr_setprotocol(&a, MUTHREAD_PRIO_INHERIT);
    muthread_mutex_init(&m, &a);
    muthread_cond_init(&c);

    muthread_t t[WAITERS];
    for (long i = 0; i < WAITERS; i++) {
        if (create_fifo(&t[i], (int) (i + 1) * 10, waiter, (void *) ((i + 1) * 10)) ==
            EPERM) {
            muprint("test-prio-wake: SKIP (needs CAP_SYS_NICE)\n");
            return EXIT_SKIP;
        }
    }
    for (;;) { /* wait until every waiter sleeps in the kernel */
        muthread_mutex_lock(&m);
        int w = waiting;
        muthread_mutex_unlock(&m);
        if (w == WAITERS)
            break;
        musleep_ns(1000000);
    }
    musleep_ns(10000000);

    muthread_mutex_lock(&m);
    released = 1;
    muthread_cond_broadcast(&c);
    muthread_mutex_unlock(&m);
    for (int i = 0; i < WAITERS; i++)
        muthread_join(t[i], NULL);

    for (int i = 0; i < WAITERS; i++) {
        muprint("%d ", order[i]);
        CHECK_EQ(order[i], (WAITERS - i) * 10);
    }
    muprint("\n");
    return report("test-prio-wake");
}
