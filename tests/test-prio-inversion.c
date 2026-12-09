/* Priority inversion with three SCHED_FIFO threads on one CPU:
 *   T1 (30) and T3 (10) share mutex m1, T2 (20) holds its own m2.
 * T3 takes m1, T2 takes m2, then T1 blocks on m1. T2 and T3 wake up at the
 * same instant; with a plain mutex T2 runs first and T1 finishes last
 * (order 2 3 1). With priority inheritance or protection T3 runs at T1's
 * priority, so the order is 3 1 2.
 *
 * Usage: test-prio-inversion none|inherit|protect   (needs CAP_SYS_NICE;
 * run pinned to one CPU, e.g. with taskset -c 1)
 */

#include "common.h"

static muthread_mutex_t m1, m2;
static uint64_t wake_at;
static _Atomic int done[3], seq;

static void finish(int who)
{
    done[atomic_fetch_add(&seq, 1)] = who;
}

static void *t1(void *arg)
{
    (void) arg;
    musleep_until(wake_at - 500000000u); /* after T3 and T2 hold their mutex */
    muthread_mutex_lock(&m1);
    finish(1);
    muthread_mutex_unlock(&m1);
    return NULL;
}

static void *t2(void *arg)
{
    (void) arg;
    muthread_mutex_lock(&m2);
    musleep_until(wake_at);
    finish(2);
    muthread_mutex_unlock(&m2);
    return NULL;
}

static void *t3(void *arg)
{
    (void) arg;
    muthread_mutex_lock(&m1);
    musleep_until(wake_at);
    finish(3);
    muthread_mutex_unlock(&m1);
    return NULL;
}

static bool streq(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return *a == *b;
}

int main(int argc, char **argv)
{
    int protocol = MUTHREAD_PRIO_NONE;
    if (argc > 1 && streq(argv[1], "inherit"))
        protocol = MUTHREAD_PRIO_INHERIT;
    else if (argc > 1 && streq(argv[1], "protect"))
        protocol = MUTHREAD_PRIO_PROTECT;

    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    muthread_mutexattr_setprotocol(&a, protocol);
    if (protocol == MUTHREAD_PRIO_PROTECT)
        muthread_mutexattr_setprioceiling(&a, 30);
    muthread_mutex_init(&m1, &a);
    muthread_mutex_init(&m2, NULL);

    wake_at = mutime_ns() + 1000000000u;
    muthread_t th[3];
    int r = create_fifo(&th[2], 10, t3, NULL);
    if (r == EPERM) {
        muprint("test-prio-inversion: SKIP (needs CAP_SYS_NICE)\n");
        return EXIT_SKIP;
    }
    if (r || create_fifo(&th[1], 20, t2, NULL) ||
        create_fifo(&th[0], 30, t1, NULL)) {
        muprint("test-prio-inversion: cannot create threads\n");
        return 2;
    }
    for (int i = 0; i < 3; i++)
        muthread_join(th[i], NULL);

    muprint("%d %d %d\n", done[0], done[1], done[2]);
    bool inverted = done[0] == 2;
    return inverted ? 1 : 0;
}
