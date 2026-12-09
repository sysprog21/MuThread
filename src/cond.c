/* Condition variables based on a sequence counter.
 *
 * A waiter reads the counter while holding the mutex, releases the mutex and
 * sleeps on the counter's futex only if the counter is unchanged. A signaller
 * that changed the predicate under the mutex and then bumps the counter is
 * therefore never missed: either the waiter's futex comparison sees the new
 * value, or the waiter is already queued when the wake-up is issued.
 *
 * With a priority-inheritance mutex the waiter uses FUTEX_WAIT_REQUEUE_PI and
 * the signaller FUTEX_CMP_REQUEUE_PI, so the kernel moves waiters onto the
 * mutex and hands it over in priority order (see the kernel document
 * Documentation/locking/futex-requeue-pi.rst).
 */

#include "internal.h"

#define INT_MAX_ ((long) 0x7fffffff)

int muthread_cond_init(muthread_cond_t *cond)
{
    atomic_init(&cond->seq, 0);
    atomic_init(&cond->pi_futex, NULL);
    return 0;
}

int muthread_cond_wait(muthread_cond_t *cond, muthread_mutex_t *mutex)
{
    struct muthread *self = muthread_self();
    if (atomic_load_explicit(&mutex->owner, memory_order_relaxed) != self)
        return EPERM;

    /* Publish the PI binding before reading the counter, and let signallers
     * bump the counter before reading the binding, both in seq_cst order:
     * then either the signaller sees the binding, or this waiter sees the
     * new counter and does not sleep at all.
     */
    if (mutex->protocol == MUTHREAD_PRIO_INHERIT)
        atomic_store(&cond->pi_futex, &mutex->futex);
    uint32_t seq = atomic_load(&cond->seq);

    /* Release a recursive mutex completely and restore its depth later. */
    unsigned long depth = mutex->count;
    mutex->count = 1;
    int r = muthread_mutex_unlock(mutex);
    if (r)
        return r;

    if (mutex->protocol == MUTHREAD_PRIO_INHERIT) {
        long w = mu_futex(&cond->seq, FUTEX_WAIT_REQUEUE_PI_PRIVATE, seq, 0,
                          &mutex->futex, 0);
        if (w == 0) {
            /* Requeued and the kernel acquired the mutex on our behalf. */
            (void) atomic_load_explicit(&mutex->futex, memory_order_acquire);
            atomic_store_explicit(&mutex->owner, self, memory_order_relaxed);
            mutex->count = depth;
            return 0;
        }
        /* EAGAIN (the counter changed) or an interrupted wait: take the mutex
         * the ordinary way. Spurious wake-ups are allowed by POSIX.
         */
    } else {
        mu_futex(&cond->seq, FUTEX_WAIT_PRIVATE, seq, 0, NULL, 0);
    }

    r = muthread_mutex_lock(mutex);
    if (r == 0)
        mutex->count = depth;
    return r;
}

static int wake(muthread_cond_t *cond, long nr_requeue)
{
    atomic_fetch_add(&cond->seq, 1);
    _Atomic uint32_t *pi_futex = atomic_load(&cond->pi_futex);

    if (pi_futex) {
        for (;;) {
            uint32_t seq = atomic_load_explicit(&cond->seq, memory_order_relaxed);
            /* nr_wake must be 1; the kernel wakes a waiter only if it can
             * take the mutex for it, otherwise it requeues the waiter.
             */
            long r = mu_futex(&cond->seq, FUTEX_CMP_REQUEUE_PI_PRIVATE, 1,
                              nr_requeue, pi_futex, seq);
            if (r >= 0)
                return 0;
            if (r != -EAGAIN)
                break; /* e.g. a stale binding: fall back to a plain wake */
        }
    }
    /* No priority-inheritance binding, or a stale one (the waiters now use
     * FUTEX_WAIT, so the kernel refused the requeue with EINVAL). FUTEX_WAKE
     * reaches only FUTEX_WAIT sleepers: the kernel rejects it with EINVAL
     * when a waiter sleeps in FUTEX_WAIT_REQUEUE_PI (futex_wake() in
     * kernel/futex/waitwake.c), even though FUTEX_WAIT_REQUEUE_PI(2const)
     * says otherwise.
     */
    mu_futex(&cond->seq, FUTEX_WAKE_PRIVATE, nr_requeue ? INT_MAX_ : 1, 0, NULL,
             0);
    return 0;
}

int muthread_cond_signal(muthread_cond_t *cond)
{
    return wake(cond, 0);
}

int muthread_cond_broadcast(muthread_cond_t *cond)
{
    return wake(cond, INT_MAX_);
}
