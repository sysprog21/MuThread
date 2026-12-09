/*
 * MuThread: a small POSIX-like thread package for Linux on x86-64 and arm64.
 *
 * MuThread creates threads with clone(2) and runs without the C library. The
 * program entry point, system calls and the thread pointer are all managed by
 * MuThread.
 *
 * Functions return 0 on success or a positive error number, as POSIX Threads
 * functions do.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>


#include <linux/errno.h>

typedef struct muthread *muthread_t;

typedef struct {
    size_t stack_size;
} muthread_attr_t;

typedef struct {
    int unused; /* no attributes yet */
} muthread_mutexattr_t;

typedef struct {
    /* 0 unlocked, 1 locked, 2 locked with possible waiters */
    _Atomic uint32_t futex;
} muthread_mutex_t;

#define MUTHREAD_MUTEX_INITIALIZER {0}

/* Threads */
int muthread_attr_init(muthread_attr_t *attr);
int muthread_attr_setstacksize(muthread_attr_t *attr, size_t size);
int muthread_create(muthread_t *thread,
                    const muthread_attr_t *attr,
                    void *(*fn)(void *),
                    void *arg);
int muthread_join(muthread_t thread, void **retval);
muthread_t muthread_self(void);

/* Mutexes */
int muthread_mutexattr_init(muthread_mutexattr_t *attr);
int muthread_mutex_init(muthread_mutex_t *mutex,
                        const muthread_mutexattr_t *attr);
int muthread_mutex_destroy(muthread_mutex_t *mutex);
int muthread_mutex_lock(muthread_mutex_t *mutex);
int muthread_mutex_trylock(muthread_mutex_t *mutex);
int muthread_mutex_unlock(muthread_mutex_t *mutex);

/* Utilities that need no C library */
int muprint(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void *mumalloc(size_t size);
void mufree(void *ptr);
uint64_t mutime_ns(void);
void musleep_until(uint64_t deadline_ns);
void musleep_ns(uint64_t ns);


static inline void musleep(unsigned int seconds)
{
    musleep_ns((uint64_t) seconds * 1000000000u);
}
