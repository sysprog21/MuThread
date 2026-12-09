/* Condition variables based on a sequence counter.
 *
 * A waiter reads the counter while holding the mutex, releases the mutex and
 * sleeps on the counter's futex only if the counter is unchanged. A signaller
 * that changed the predicate under the mutex and then bumps the counter is
 * therefore never missed: either the waiter's futex comparison sees the new
 * value, or the waiter is already queued when the wake-up is issued.

 */

#include "internal.h"

#define INT_MAX_ ((long) 0x7fffffff)

int muthread_cond_init(muthread_cond_t *cond)
{
    atomic_init(&cond->seq, 0);
    return 0;
}

int muthread_cond_wait(muthread_cond_t *cond, muthread_mutex_t *mutex)
{
    struct muthread *self = muthread_self();
    if (atomic_load_explicit(&mutex->owner, memory_order_relaxed) != self)
        return EPERM;

    uint32_t seq = atomic_load_explicit(&cond->seq, memory_order_relaxed);

    /* Release a recursive mutex completely and restore its depth later. */
    unsigned long depth = mutex->count;
    mutex->count = 1;
    int r = muthread_mutex_unlock(mutex);
    if (r)
        return r;

    /* Returns at once with EAGAIN if a signal already bumped the counter.
     * Spurious wake-ups are allowed by POSIX.
     */
    mu_futex(&cond->seq, FUTEX_WAIT_PRIVATE, seq, 0, NULL, 0);

    r = muthread_mutex_lock(mutex);
    if (r == 0)
        mutex->count = depth;
    return r;
}

static int wake(muthread_cond_t *cond, long count)
{
    atomic_fetch_add_explicit(&cond->seq, 1, memory_order_release);
    mu_futex(&cond->seq, FUTEX_WAKE_PRIVATE, count, 0, NULL, 0);
    return 0;
}

int muthread_cond_signal(muthread_cond_t *cond)
{
    return wake(cond, 1);
}

int muthread_cond_broadcast(muthread_cond_t *cond)
{
    return wake(cond, INT_MAX_);
}
