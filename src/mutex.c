/* Mutexes: normal, error-checking and recursive types, each combinable with
 * the priority inheritance or priority protection protocol.
 *
 * Without priority inheritance the futex word holds 0 (unlocked), 1 (locked)
 * or 2 (locked, waiters possible), the algorithm of "Mutex, Take 3" in
 * Ulrich Drepper's "Futexes Are Tricky". With priority inheritance it follows
 * the kernel's PI futex protocol, so the kernel knows the owner and can boost
 * it.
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

static int pi_lock(_Atomic uint32_t *f, uint32_t tid)
{
    uint32_t c = 0;
    if (atomic_compare_exchange_strong_explicit(f, &c, tid, memory_order_acquire,
                                                memory_order_relaxed))
        return 0;
    for (;;) {
        long r = mu_futex(f, FUTEX_LOCK_PI_PRIVATE, 0, 0, NULL, 0);
        if (r == 0)
            break;
        if (r != -EINTR && r != -EAGAIN)
            return (int) -r; /* e.g. EDEADLK detected by the kernel */
    }
    /* The kernel handed the lock over by updating the futex word with an
     * atomic compare-and-swap, which continues the release sequence of the
     * previous owner's release operation (see pi_unlock). Reading the word
     * with acquire order therefore synchronizes with that owner in the C
     * memory model, and ThreadSanitizer sees the same ordering.
     */
    (void) atomic_load_explicit(f, memory_order_acquire);
    return 0;
}

static bool pi_trylock(_Atomic uint32_t *f, uint32_t tid)
{
    uint32_t c = 0;
    return atomic_compare_exchange_strong_explicit(
        f, &c, tid, memory_order_acquire, memory_order_relaxed);
}

static int pi_unlock(_Atomic uint32_t *f, uint32_t tid)
{
    uint32_t c = tid;
    if (atomic_compare_exchange_strong_explicit(f, &c, 0, memory_order_release,
                                                memory_order_relaxed))
        return 0;
    /* FUTEX_WAITERS is set: the kernel must pick and wake the next owner.
     * The release RMW (which keeps the value) orders the critical section
     * before the hand-over for the C memory model.
     */
    atomic_fetch_or_explicit(f, 0, memory_order_release);
    long r = mu_futex(f, FUTEX_UNLOCK_PI_PRIVATE, 0, 0, NULL, 0);
    return r < 0 ? (int) -r : 0;
}

int muthread_mutexattr_init(muthread_mutexattr_t *attr)
{
    attr->type = MUTHREAD_MUTEX_DEFAULT;
    attr->protocol = MUTHREAD_PRIO_NONE;
    attr->prioceiling = 0;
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

int muthread_mutexattr_setprotocol(muthread_mutexattr_t *attr, int protocol)
{
    if (protocol != MUTHREAD_PRIO_NONE && protocol != MUTHREAD_PRIO_INHERIT &&
        protocol != MUTHREAD_PRIO_PROTECT)
        return EINVAL;
    attr->protocol = protocol;
    return 0;
}

int muthread_mutexattr_setprioceiling(muthread_mutexattr_t *attr,
                                      int prioceiling)
{
    if (prioceiling < 1 || prioceiling > MU_PRIO_MAX)
        return EINVAL;
    attr->prioceiling = prioceiling;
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
    if (attr->protocol == MUTHREAD_PRIO_PROTECT && attr->prioceiling == 0)
        return EINVAL;
    atomic_init(&mutex->futex, 0);
    mutex->type = (uint8_t) attr->type;
    mutex->protocol = (uint8_t) attr->protocol;
    mutex->prioceiling = (uint8_t) attr->prioceiling;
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

    switch (mutex->protocol) {
    case MUTHREAD_PRIO_INHERIT:
        if (try) {
            if (!pi_trylock(&mutex->futex, self->tid))
                return EBUSY;
        } else if ((r = pi_lock(&mutex->futex, self->tid)) != 0) {
            /* The kernel detected a deadlock. POSIX requires a normal
             * mutex to deadlock rather than report it, so block forever,
             * as glibc does; the other types return the error.
             */
            if (r == EDEADLK && mutex->type == MUTHREAD_MUTEX_NORMAL) {
                _Atomic uint32_t never = 0;
                for (;;)
                    mu_futex(&never, FUTEX_WAIT_PRIVATE, 0, 0, NULL, 0);
            }
            return r;
        }
        break;
    case MUTHREAD_PRIO_PROTECT:
        /* Raise the priority before waiting, so a lower-priority holder
         * cannot be preempted by the threads this ceiling protects against.
         */
        if ((r = mu_pp_raise(self, mutex->prioceiling)) != 0)
            return r;
        if (try) {
            if (!word_trylock(&mutex->futex)) {
                mu_pp_lower(self, mutex->prioceiling);
                return EBUSY;
            }
        } else {
            word_lock(&mutex->futex);
        }
        break;
    default:
        if (try) {
            if (!word_trylock(&mutex->futex))
                return EBUSY;
        } else {
            word_lock(&mutex->futex);
        }
        break;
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
    /* The protocols keep per-owner state (the TID in the futex word, the
     * priority-ceiling counts), so they check the owner for every type.
     */
    if (mutex->type != MUTHREAD_MUTEX_NORMAL ||
        mutex->protocol != MUTHREAD_PRIO_NONE) {
        if (atomic_load_explicit(&mutex->owner, memory_order_relaxed) != self)
            return EPERM;
        if (mutex->type == MUTHREAD_MUTEX_RECURSIVE && --mutex->count > 0)
            return 0;
    }
    atomic_store_explicit(&mutex->owner, NULL, memory_order_relaxed);
    mutex->count = 0;

    switch (mutex->protocol) {
    case MUTHREAD_PRIO_INHERIT:
        return pi_unlock(&mutex->futex, self->tid);
    case MUTHREAD_PRIO_PROTECT:
        word_unlock(&mutex->futex);
        mu_pp_lower(self, mutex->prioceiling);
        return 0;
    default:
        word_unlock(&mutex->futex);
        return 0;
    }
}
