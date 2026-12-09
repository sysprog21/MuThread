/* Lock throughput, after lock_test.c by attractivechaos
 * (https://github.com/attractivechaos/benchmarks): t threads process n*m
 * items; each item costs a computation outside the lock and flips one bit
 * of a shared array inside it.
 *
 * Usage: bench [-t threads] [-n size] [-m repeat] [-p none|inherit]
 */

#include "common.h"

typedef struct {
    long n, m, start, step;
    uint64_t *bits;
} worker_t;

static muthread_mutex_t lock;

static void *worker(void *data)
{
    worker_t *w = data;
    for (long i = w->start; i < w->n * w->m; i += w->step) {
        uint64_t x = (uint64_t) i * i * i % (uint64_t) w->n;
        uint64_t y = 1ULL << (x & 0x3f);
        muthread_mutex_lock(&lock);
        w->bits[x >> 6] ^= y;
        muthread_mutex_unlock(&lock);
    }
    return NULL;
}

static long parse(const char *s)
{
    long v = 0;
    while (*s >= '0' && *s <= '9')
        v = v * 10 + (*s++ - '0');
    return v;
}

int main(int argc, char **argv)
{
    long threads = 1, n = 1000000, m = 100;
    int protocol = MUTHREAD_PRIO_NONE;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (argv[i][1] == 't')
            threads = parse(argv[i + 1]);
        else if (argv[i][1] == 'n')
            n = parse(argv[i + 1]);
        else if (argv[i][1] == 'm')
            m = parse(argv[i + 1]);
        else if (argv[i][1] == 'p' && argv[i + 1][0] == 'i')
            protocol = MUTHREAD_PRIO_INHERIT;
    }

    muthread_mutexattr_t a;
    muthread_mutexattr_init(&a);
    muthread_mutexattr_setprotocol(&a, protocol);
    muthread_mutex_init(&lock, &a);

    size_t words = (size_t) (n + 63) / 64;
    uint64_t *bits = mumalloc(words * sizeof(uint64_t));
    worker_t *w = mumalloc(sizeof(worker_t) * (size_t) threads);
    muthread_t *tid = mumalloc(sizeof(muthread_t) * (size_t) threads);
    for (size_t i = 0; i < words; i++)
        bits[i] = 0;

    uint64_t start = mutime_ns();
    for (long i = 0; i < threads; i++) {
        w[i] = (worker_t){n, m, i, threads, bits};
        muthread_create(&tid[i], NULL, worker, &w[i]);
    }
    for (long i = 0; i < threads; i++)
        muthread_join(tid[i], NULL);
    uint64_t elapsed = mutime_ns() - start;

    uint64_t z = 0;
    for (size_t i = 0; i < words; i++)
        z ^= bits[i];
    /* Each bit is flipped m times per value hitting it, so the XOR of all
     * words is 0 when m is even.
     */
    muprint("threads=%ld n=%ld m=%ld hash=%lx time=%lu.%03lu s\n", threads, n,
            m, (unsigned long) z, (unsigned long) (elapsed / 1000000000u),
            (unsigned long) (elapsed / 1000000u % 1000u));
    mufree(bits);
    mufree(w);
    mufree(tid);
    return (m % 2 == 0 && z != 0) ? 1 : 0;
}
