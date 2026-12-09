/* Mutexes: normal, error-checking and recursive types.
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
    attr->type = MUTHREAD_MUTEX_DEFAULT;
    return 0;
}

int muthread_mutexattr_settype(muthread_mutexattr_t *attr, int type)
{
    if (type != MUTHREAD_MUTEX_NORMAL && type != MUTHREAD_MUTEX_ERRORCHECK &&
        type != MUTHREAD_MUTEX_RECURSIVE)
        return EINVAL;
    attr->type = type;
    return 0;
}

int muthread_mutex_init(muthread_mutex_t *mutex,
                        const muthread_mutexattr_t *attr)
{
    muthread_mutexattr_t def;
    if (!attr) {
        muthread_mutexattr_init(&def);
        attr = &def;
    }
    atomic_init(&mutex->futex, 0);
    mutex->type = (uint8_t) attr->type;
    atomic_init(&mutex->owner, NULL);
    mutex->count = 0;
    return 0;
}

int muthread_mutex_destroy(muthread_mutex_t *mutex)
{
    return atomic_load_explicit(&mutex->futex, memory_order_relaxed) ? EBUSY
                                                                       : 0;
}

/* Handle a lock request by the current owner, as POSIX specifies: a
 * recursive mutex counts the request; otherwise trylock fails with EBUSY,
 * lock on an error-checking mutex with EDEADLK, and lock on a normal mutex
 * deadlocks. Returns -1 if the caller must really acquire the mutex.
 */
static int relock(muthread_mutex_t *mutex, struct muthread *self, bool try)
{
    if (atomic_load_explicit(&mutex->owner, memory_order_relaxed) != self)
        return -1;
    if (mutex->type == MUTHREAD_MUTEX_RECURSIVE) {
        if (mutex->count == (unsigned long) -1)
            return EAGAIN;
        mutex->count++;
        return 0;
    }
    if (try)
        return EBUSY;
    if (mutex->type == MUTHREAD_MUTEX_ERRORCHECK)
        return EDEADLK;
    return -1;
}

static int acquire(muthread_mutex_t *mutex, struct muthread *self, bool try)
{
    int r = relock(mutex, self, try);
    if (r >= 0)
        return r;

    if (try) {
        if (!word_trylock(&mutex->futex))
            return EBUSY;
    } else {
        word_lock(&mutex->futex);
    }
    atomic_store_explicit(&mutex->owner, self, memory_order_relaxed);
    mutex->count = 1;
    return 0;
}

int muthread_mutex_lock(muthread_mutex_t *mutex)
{
    return acquire(mutex, muthread_self(), false);
}

int muthread_mutex_trylock(muthread_mutex_t *mutex)
{
    return acquire(mutex, muthread_self(), true);
}

int muthread_mutex_unlock(muthread_mutex_t *mutex)
{
    struct muthread *self = muthread_self();
    if (mutex->type != MUTHREAD_MUTEX_NORMAL) {
        if (atomic_load_explicit(&mutex->owner, memory_order_relaxed) != self)
            return EPERM;
        if (mutex->type == MUTHREAD_MUTEX_RECURSIVE && --mutex->count > 0)
            return 0;
    }
    atomic_store_explicit(&mutex->owner, NULL, memory_order_relaxed);
    mutex->count = 0;

    word_unlock(&mutex->futex);
    return 0;
}
