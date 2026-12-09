/* Condition variables: a bounded buffer with several producers and consumers,
 * once with an ordinary mutex and once with a priority-inheritance mutex
 * (which makes signal and broadcast use FUTEX_CMP_REQUEUE_PI).
 */

#include "common.h"

#define CAP 8
#define PRODUCERS 3
#define CONSUMERS 3
#define ITEMS 50000 /* per producer */

static muthread_mutex_t m;
static muthread_cond_t not_full, not_empty;
static long buf[CAP];
static int head, tail, count;
static long consumed_sum;
static int consumed_items;

static void *producer(void *arg)
{
    long base = (long) arg * ITEMS;
    for (long i = 1; i <= ITEMS; i++) {
        muthread_mutex_lock(&m);
        while (count == CAP)
            muthread_cond_wait(&not_full, &m);
        buf[tail] = base + i;
        tail = (tail + 1) % CAP;
        count++;
        muthread_cond_signal(&not_empty);
        muthread_mutex_unlock(&m);
    }
    return NULL;
}

static void *consumer(void *arg)
{
    (void) arg;
    for (;;) {
        muthread_mutex_lock(&m);
        while (count == 0 && consumed_items < PRODUCERS * ITEMS)
            muthread_cond_wait(&not_empty, &m);
        if (count == 0) { /* everything consumed */
            muthread_mutex_unlock(&m);
            return NULL;
        }
        consumed_sum += buf[head];
        head = (head + 1) % CAP;
        count--;
        if (++consumed_items == PRODUCERS * ITEMS)
            muthread_cond_broadcast(&not_empty); /* release the others */
        muthread_cond_signal(&not_full);
        muthread_mutex_unlock(&m);
    }
}

static void run(const char *name, int protocol)
{
    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    muthread_mutexattr_setprotocol(&a, protocol);
    CHECK_EQ(muthread_mutex_init(&m, &a), 0);
    muthread_cond_init(&not_full);
    muthread_cond_init(&not_empty);
    head = tail = count = 0;
    consumed_sum = 0;
    consumed_items = 0;

    muthread_t p[PRODUCERS], c[CONSUMERS];
    for (long i = 0; i < CONSUMERS; i++)
        CHECK_EQ(muthread_create(&c[i], NULL, consumer, NULL), 0);
    for (long i = 0; i < PRODUCERS; i++)
        CHECK_EQ(muthread_create(&p[i], NULL, producer, (void *) i), 0);
    for (int i = 0; i < PRODUCERS; i++)
        muthread_join(p[i], NULL);
    for (int i = 0; i < CONSUMERS; i++)
        muthread_join(c[i], NULL);

    long n = (long) PRODUCERS * ITEMS;
    CHECK_EQ(consumed_items, n);
    CHECK_EQ(consumed_sum, n * (n + 1) / 2);
    muprint("  %s: %d items\n", name, consumed_items);
}

/* A condition variable outlives the mutex it was used with: after its
 * waiters are gone, the mutex is destroyed and freed, the condition variable
 * is signalled without waiters, then reused with another mutex. Signal and
 * broadcast are also sent without holding the mutex.
 */
static muthread_cond_t reused;
static muthread_mutex_t *current_mutex;
static int ready;

static void *waiter(void *arg)
{
    (void) arg;
    muthread_mutex_lock(current_mutex);
    while (!ready)
        muthread_cond_wait(&reused, current_mutex);
    muthread_mutex_unlock(current_mutex);
    return NULL;
}

static void reuse_round(int protocol)
{
    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    muthread_mutexattr_setprotocol(&a, protocol);
    current_mutex = mumalloc(sizeof(*current_mutex));
    CHECK_EQ(muthread_mutex_init(current_mutex, &a), 0);
    ready = 0;

    muthread_t t[4];
    for (int i = 0; i < 4; i++)
        CHECK_EQ(muthread_create(&t[i], NULL, waiter, NULL), 0);
    musleep_ns(20000000);
    muthread_mutex_lock(current_mutex);
    ready = 1;
    muthread_mutex_unlock(current_mutex);
    CHECK_EQ(muthread_cond_broadcast(&reused), 0); /* without the mutex */
    for (int i = 0; i < 4; i++)
        muthread_join(t[i], NULL);

    CHECK_EQ(muthread_mutex_destroy(current_mutex), 0);
    mufree(current_mutex);
    CHECK_EQ(muthread_cond_signal(&reused), 0); /* no waiters, mutex gone */
    CHECK_EQ(muthread_cond_broadcast(&reused), 0);
}

int main(void)
{
    run("normal mutex", MUTHREAD_PRIO_NONE);
    run("priority-inheritance mutex", MUTHREAD_PRIO_INHERIT);

    muthread_cond_init(&reused);
    reuse_round(MUTHREAD_PRIO_INHERIT);
    reuse_round(MUTHREAD_PRIO_NONE);
    reuse_round(MUTHREAD_PRIO_INHERIT);
    muprint("  condition variable reused across mutexes\n");
    return report("test-cond");
}
