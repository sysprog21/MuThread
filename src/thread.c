/* Native threads: program start-up, thread creation with clone(2) and join.
 * Nothing here uses the C library.
 */

#include <linux/mman.h>
#include <linux/sched.h> /* CLONE_* */

#include "internal.h"

#define DEFAULT_STACK_SIZE (256 * 1024)
#define MIN_STACK_SIZE (16 * 1024)
#define ARCH_SET_FS 0x1002
#define AT_PAGESZ_ 6

long mu_clone(unsigned long flags, void *stack_top, _Atomic uint32_t *ptid,
              _Atomic uint32_t *ctid, void *tls, void (*fn)(void *), void *arg);
void mu_start(long *sp) __attribute__((noreturn, used));
int main(int argc, char **argv, char **envp);

static struct muthread main_thread;
static size_t page_size = 4096; /* replaced by AT_PAGESZ at start-up */

static void set_thread_pointer(struct muthread *t)
{
#if defined(__x86_64__)
    mu_syscall2(__NR_arch_prctl, ARCH_SET_FS, t);
#else
    __asm__ volatile("msr tpidr_el0, %0" ::"r"(t));
#endif
}

static __attribute__((noreturn)) void exit_group(int status)
{
    for (;;)
        mu_syscall1(__NR_exit_group, status);
}

void mu_start(long *sp)
{
    int argc = (int) sp[0];
    char **argv = (char **) (sp + 1);
    char **envp = argv + argc + 1;

    /* The auxiliary vector follows the environment. arm64 kernels may use
     * 16 or 64 KiB pages, so the guard page size comes from AT_PAGESZ.
     */
    char **p = envp;
    while (*p)
        p++;
    for (unsigned long *auxv = (unsigned long *) (p + 1); auxv[0]; auxv += 2)
        if (auxv[0] == AT_PAGESZ_)
            page_size = auxv[1];

    main_thread.self = &main_thread;
    main_thread.tid = mu_gettid();
    atomic_init(&main_thread.tid_futex, main_thread.tid);
    set_thread_pointer(&main_thread);
    exit_group(main(argc, argv, envp));
}

muthread_t muthread_self(void)
{
    return mu_tp_get();
}

int muthread_attr_init(muthread_attr_t *attr)
{
    attr->stack_size = DEFAULT_STACK_SIZE;
    return 0;
}

int muthread_attr_setstacksize(muthread_attr_t *attr, size_t size)
{
    if (size < MIN_STACK_SIZE)
        return EINVAL;
    attr->stack_size = size;
    return 0;
}

static __attribute__((noreturn)) void thread_entry(void *arg)
{
    struct muthread *self = arg;

    self->retval = self->fn(self->arg);
    /* The kernel clears tid_futex with a plain store, which carries no
     * ordering in the C memory model; this release store does, so join
     * sees retval and everything else the thread wrote.
     */
    atomic_store_explicit(&self->done, 1, memory_order_release);

    /* Exit this thread only. The kernel then clears tid_futex and wakes
     * muthread_join(), which releases the stack we are still running on.
     */
    for (;;)
        mu_syscall1(__NR_exit, 0);
}

int muthread_create(muthread_t *thread,
                    const muthread_attr_t *attr,
                    void *(*fn)(void *),
                    void *arg)
{
    muthread_attr_t def;
    if (!attr) {
        muthread_attr_init(&def);
        attr = &def;
    }

    struct muthread *t = mumalloc(sizeof(*t));
    if (!t)
        return EAGAIN;
    *t = (struct muthread){0};
    t->self = t;
    t->fn = fn;
    t->arg = arg;

    /* The stack has a guard page at its low end, so an overflow faults
     * instead of silently corrupting memory.
     */
    if (attr->stack_size > (size_t) -1 - 2 * page_size) {
        mufree(t);
        return EAGAIN;
    }
    t->stack_size = ((attr->stack_size + page_size - 1) & ~(page_size - 1)) +
                    page_size;
    long s = mu_syscall6(__NR_mmap, 0, t->stack_size, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_STACK, -1, 0);
    if (s < 0 && s > -4096) {
        mufree(t);
        return EAGAIN;
    }
    t->stack = (void *) s;
    if (mu_syscall3(__NR_mprotect, t->stack, page_size, PROT_NONE) < 0) {
        mu_syscall2(__NR_munmap, t->stack, t->stack_size);
        mufree(t);
        return EAGAIN;
    }

    *thread = t; /* the child may read the handle as soon as it runs */

    unsigned long flags = CLONE_VM | CLONE_FS | CLONE_FILES | CLONE_SIGHAND |
                          CLONE_THREAD | CLONE_SYSVSEM | CLONE_SETTLS |
                          CLONE_PARENT_SETTID | CLONE_CHILD_CLEARTID;
    long tid = mu_clone(flags, (char *) t->stack + t->stack_size, &t->tid_futex,
                        &t->tid_futex, t, thread_entry, t);
    if (tid < 0) {
        mu_syscall2(__NR_munmap, t->stack, t->stack_size);
        mufree(t);
        return (int) -tid;
    }
    t->tid = (uint32_t) tid;
    return 0;
}

int muthread_join(muthread_t thread, void **retval)
{
    if (thread == muthread_self())
        return EDEADLK;

    /* The kernel clears tid_futex when the thread exits and wakes this
     * address without FUTEX_PRIVATE_FLAG, so wait without it as well.
     */
    uint32_t tid;
    while ((tid = atomic_load_explicit(&thread->tid_futex,
                                       memory_order_relaxed)) != 0)
        mu_futex(&thread->tid_futex, FUTEX_WAIT, tid, 0, NULL, 0);
    /* Set before the thread exited, so this does not actually spin. */
    while (!atomic_load_explicit(&thread->done, memory_order_acquire))
        mu_spin_hint();

    if (retval)
        *retval = thread->retval;
    mu_syscall2(__NR_munmap, thread->stack, thread->stack_size);
    mufree(thread);
    return 0;
}

/* The compiler may emit calls to these even in freestanding code. The
 * volatile accesses keep it from turning the loops back into calls to the
 * very functions being defined.
 */
void *memset(void *dst, int c, size_t n)
{
    volatile unsigned char *d = dst;
    while (n--)
        *d++ = (unsigned char) c;
    return dst;
}

void *memcpy(void *restrict dst, const void *restrict src, size_t n)
{
    volatile unsigned char *d = dst;
    const unsigned char *s = src;
    while (n--)
        *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n)
{
    volatile unsigned char *d = dst;
    const unsigned char *s = src;
    if ((const unsigned char *) dst < s) {
        while (n--)
            *d++ = *s++;
    } else {
        while (n--)
            d[n] = s[n];
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const volatile unsigned char *x = a, *y = b;
    for (; n; n--, x++, y++)
        if (*x != *y)
            return *x - *y;
    return 0;
}
