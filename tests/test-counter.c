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
    (void) arg;
    for (int i = 0; i < iters; i++) {
        muthread_mutex_lock(&m);
        counter++;
        muthread_mutex_unlock(&m);
    }
    return NULL;
}

static void run(const char *name)
{
    CHECK_EQ(muthread_mutex_init(&m, NULL), 0);

    iters = ITERS;
    counter = 0;
    muthread_t t[THREADS];
    uint64_t start = mutime_ns();
    for (int i = 0; i < THREADS; i++)
        CHECK_EQ(muthread_create(&t[i], NULL, worker, NULL), 0);
    for (int i = 0; i < THREADS; i++)
        muthread_join(t[i], NULL);
    CHECK_EQ(counter, (long) THREADS * iters);
    muprint("  %s: %lu us\n", name,
            (unsigned long) ((mutime_ns() - start) / 1000));
}

int main(void)
{
    run("normal");
    return report("test-counter");
}
