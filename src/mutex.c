/* Mutexes.
 *
 * The futex word holds 0 (unlocked), 1 (locked) or 2 (locked, waiters
 * possible), the algorithm of "Mutex, Take 3" in Ulrich Drepper's "Futexes
 * Are Tricky".
 */

#include "internal.h"

static void word_lock(_Atomic uint32_t *f)
{
    uint32_t c = 0;
    if (atomic_compare_exchange_strong_explicit(f, &c, 1, memory_order_acquire,
                                                memory_order_relaxed))
        return;
    if (c != 2)
        c = atomic_exchange_explicit(f, 2, memory_order_acquire);
    while (c != 0) {
        mu_futex(f, FUTEX_WAIT_PRIVATE, 2, 0, NULL, 0);
        c = atomic_exchange_explicit(f, 2, memory_order_acquire);
    }
}

static bool word_trylock(_Atomic uint32_t *f)
{
    uint32_t c = 0;
    return atomic_compare_exchange_strong_explicit(
        f, &c, 1, memory_order_acquire, memory_order_relaxed);
}

static void word_unlock(_Atomic uint32_t *f)
{
    if (atomic_exchange_explicit(f, 0, memory_order_release) == 2)
        mu_futex(f, FUTEX_WAKE_PRIVATE, 1, 0, NULL, 0);
}

int muthread_mutexattr_init(muthread_mutexattr_t *attr)
{
    attr->unused = 0;
    return 0;
}

int muthread_mutex_init(muthread_mutex_t *mutex,
                        const muthread_mutexattr_t *attr)
{
    (void) attr;
    atomic_init(&mutex->futex, 0);
    return 0;
}

int muthread_mutex_destroy(muthread_mutex_t *mutex)
{
    return atomic_load_explicit(&mutex->futex, memory_order_relaxed) ? EBUSY
                                                                       : 0;
}

int muthread_mutex_lock(muthread_mutex_t *mutex)
{
    word_lock(&mutex->futex);
    return 0;
}

int muthread_mutex_trylock(muthread_mutex_t *mutex)
{
    return word_trylock(&mutex->futex) ? 0 : EBUSY;
}

int muthread_mutex_unlock(muthread_mutex_t *mutex)
{
    word_unlock(&mutex->futex);
    return 0;
}
