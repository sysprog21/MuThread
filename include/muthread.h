/*
 * MuThread: a small POSIX-like thread package for Linux on x86-64 and arm64.
 *
 * Three build modes share this header:
 * - native (default): MuThread creates threads with clone(2) and runs without
 *   the C library. The program entry point, system calls and the thread
 *   pointer are all managed by MuThread.
 * - hosted (MUTHREAD_HOSTED): threads come from the C library's pthread_create,
 *   while mutexes and condition variables are MuThread's own. This mode exists
 *   so that ThreadSanitizer, AddressSanitizer and UBSan can check them.
 * - pthread (MUTHREAD_USE_PTHREAD): every muthread_* name maps to the
 *   corresponding POSIX Threads function, for comparison.
 *
 * Functions return 0 on success or a positive error number, as POSIX Threads
 * functions do.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(MUTHREAD_USE_PTHREAD)

#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

typedef pthread_t muthread_t;
typedef pthread_attr_t muthread_attr_t;
typedef pthread_mutex_t muthread_mutex_t;
typedef pthread_mutexattr_t muthread_mutexattr_t;
typedef pthread_cond_t muthread_cond_t;

#define MUTHREAD_MUTEX_NORMAL PTHREAD_MUTEX_NORMAL
#define MUTHREAD_MUTEX_ERRORCHECK PTHREAD_MUTEX_ERRORCHECK
#define MUTHREAD_MUTEX_RECURSIVE PTHREAD_MUTEX_RECURSIVE
#define MUTHREAD_MUTEX_DEFAULT PTHREAD_MUTEX_DEFAULT
#define MUTHREAD_PRIO_NONE PTHREAD_PRIO_NONE
#define MUTHREAD_PRIO_INHERIT PTHREAD_PRIO_INHERIT
#define MUTHREAD_PRIO_PROTECT PTHREAD_PRIO_PROTECT
#define MUTHREAD_INHERIT_SCHED PTHREAD_INHERIT_SCHED
#define MUTHREAD_EXPLICIT_SCHED PTHREAD_EXPLICIT_SCHED
#define MUTHREAD_MUTEX_INITIALIZER PTHREAD_MUTEX_INITIALIZER
#define MUTHREAD_COND_INITIALIZER PTHREAD_COND_INITIALIZER

#define muthread_attr_init pthread_attr_init
#define muthread_attr_setstacksize pthread_attr_setstacksize
#define muthread_attr_setschedpolicy pthread_attr_setschedpolicy
#define muthread_attr_setschedparam pthread_attr_setschedparam
#define muthread_attr_setinheritsched pthread_attr_setinheritsched
#define muthread_create pthread_create
#define muthread_join pthread_join
#define muthread_self pthread_self
#define muthread_getschedparam pthread_getschedparam
#define muthread_mutexattr_init pthread_mutexattr_init
#define muthread_mutexattr_settype pthread_mutexattr_settype
#define muthread_mutexattr_setprotocol pthread_mutexattr_setprotocol
#define muthread_mutexattr_setprioceiling pthread_mutexattr_setprioceiling
#define muthread_mutex_init pthread_mutex_init
#define muthread_mutex_destroy pthread_mutex_destroy
#define muthread_mutex_lock pthread_mutex_lock
#define muthread_mutex_trylock pthread_mutex_trylock
#define muthread_mutex_unlock pthread_mutex_unlock
#define muthread_cond_init(c) pthread_cond_init(c, NULL)
#define muthread_cond_wait pthread_cond_wait
#define muthread_cond_signal pthread_cond_signal
#define muthread_cond_broadcast pthread_cond_broadcast

#define muprint printf
#define mumalloc malloc
#define mufree free

static inline uint64_t mutime_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000u + (uint64_t) ts.tv_nsec;
}

static inline void musleep_until(uint64_t deadline_ns)
{
    struct timespec ts = {.tv_sec = (time_t) (deadline_ns / 1000000000u),
                          .tv_nsec = (long) (deadline_ns % 1000000000u)};
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR)
        ;
}

static inline void musleep_ns(uint64_t ns)
{
    musleep_until(mutime_ns() + ns);
}

#else /* native and hosted modes */

#if defined(MUTHREAD_HOSTED)
#include <errno.h>
#include <sched.h>
#else
#include <linux/errno.h>
#include <linux/sched.h> /* SCHED_* */

struct sched_param {
    int sched_priority;
};
#endif

enum {
    MUTHREAD_MUTEX_NORMAL = 0,
    MUTHREAD_MUTEX_ERRORCHECK = 1,
    MUTHREAD_MUTEX_RECURSIVE = 2,
    MUTHREAD_MUTEX_DEFAULT = MUTHREAD_MUTEX_NORMAL,
};

enum {
    MUTHREAD_PRIO_NONE = 0,
    MUTHREAD_PRIO_INHERIT = 1,
    MUTHREAD_PRIO_PROTECT = 2,
};

enum {
    MUTHREAD_INHERIT_SCHED = 0,
    MUTHREAD_EXPLICIT_SCHED = 1,
};

typedef struct muthread *muthread_t;

typedef struct {
    size_t stack_size;
    int inherit;
    int policy;
    int priority;
} muthread_attr_t;

typedef struct {
    int type;
    int protocol;
    int prioceiling;
} muthread_mutexattr_t;

typedef struct {
    /* Futex word. With MUTHREAD_PRIO_INHERIT it follows the kernel's PI futex
     * protocol (0 or the owner's TID, plus FUTEX_WAITERS); otherwise 0 means
     * unlocked, 1 locked, 2 locked with possible waiters.
     */
    _Atomic uint32_t futex;
    _Atomic(muthread_t) owner;
    unsigned long count; /* recursion depth, only touched by the owner */
    /* Kept away from the futex word, so that a compiler merging adjacent
     * loads never reads the atomic word with a plain access.
     */
    uint8_t type;
    uint8_t protocol;
    uint8_t prioceiling;
} muthread_mutex_t;

typedef struct {
    _Atomic uint32_t seq;
    /* Futex word of the priority-inheritance mutex used by the waiters, or
     * NULL. Only its address is used, so a stale value after the mutex is
     * destroyed is harmless: the kernel validates it.
     */
    _Atomic(_Atomic uint32_t *) pi_futex;
} muthread_cond_t;

#define MUTHREAD_MUTEX_INITIALIZER {0}
#define MUTHREAD_COND_INITIALIZER {0}

/* Threads */
int muthread_attr_init(muthread_attr_t *attr);
int muthread_attr_setstacksize(muthread_attr_t *attr, size_t size);
int muthread_attr_setschedpolicy(muthread_attr_t *attr, int policy);
int muthread_attr_setschedparam(muthread_attr_t *attr,
                                const struct sched_param *param);
int muthread_attr_setinheritsched(muthread_attr_t *attr, int inherit);
int muthread_create(muthread_t *thread,
                    const muthread_attr_t *attr,
                    void *(*fn)(void *),
                    void *arg);
int muthread_join(muthread_t thread, void **retval);
muthread_t muthread_self(void);
int muthread_getschedparam(muthread_t thread,
                           int *policy,
                           struct sched_param *param);

/* Mutexes */
int muthread_mutexattr_init(muthread_mutexattr_t *attr);
int muthread_mutexattr_settype(muthread_mutexattr_t *attr, int type);
int muthread_mutexattr_setprotocol(muthread_mutexattr_t *attr, int protocol);
int muthread_mutexattr_setprioceiling(muthread_mutexattr_t *attr,
                                      int prioceiling);
int muthread_mutex_init(muthread_mutex_t *mutex,
                        const muthread_mutexattr_t *attr);
int muthread_mutex_destroy(muthread_mutex_t *mutex);
int muthread_mutex_lock(muthread_mutex_t *mutex);
int muthread_mutex_trylock(muthread_mutex_t *mutex);
int muthread_mutex_unlock(muthread_mutex_t *mutex);

/* Condition variables. A condition variable used with a
 * MUTHREAD_PRIO_INHERIT mutex hands waiters over with FUTEX_CMP_REQUEUE_PI,
 * so they are woken in priority order and never wait on the mutex without
 * the kernel knowing.
 *
 * A signal sent without holding the mutex may wake a higher-priority thread
 * that started waiting after the signal instead of one already waiting,
 * because the kernel queues waiters by priority (glibc bug 13165 describes
 * the same effect). Signal while holding the mutex when this matters.
 */
int muthread_cond_init(muthread_cond_t *cond);
int muthread_cond_wait(muthread_cond_t *cond, muthread_mutex_t *mutex);
int muthread_cond_signal(muthread_cond_t *cond);
int muthread_cond_broadcast(muthread_cond_t *cond);

/* Utilities that work in every mode */
int muprint(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void *mumalloc(size_t size);
void mufree(void *ptr);
uint64_t mutime_ns(void);
void musleep_until(uint64_t deadline_ns);
void musleep_ns(uint64_t ns);

#endif

static inline void musleep(unsigned int seconds)
{
    musleep_ns((uint64_t) seconds * 1000000000u);
}
