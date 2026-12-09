/* Architecture-specific primitives: raw system calls, the thread pointer and
 * the spin-wait hint.
 */

#pragma once

#if defined(__x86_64__)

static inline long mu_syscall6(long n, long a, long b, long c, long d, long e,
                               long f)
{
    register long r10 __asm__("r10") = d;
    register long r8 __asm__("r8") = e;
    register long r9 __asm__("r9") = f;
    long ret;
    __asm__ volatile("syscall"
                     : "=a"(ret)
                     : "a"(n), "D"(a), "S"(b), "d"(c), "r"(r10), "r"(r8),
                       "r"(r9)
                     : "rcx", "r11", "memory");
    return ret;
}

/* The thread descriptor starts with a pointer to itself, and the fs base
 * points at the descriptor, as in the x86-64 TLS ABI.
 */
static inline void *mu_tp_get(void)
{
    void *p;
    __asm__("mov %%fs:0, %0" : "=r"(p));
    return p;
}

static inline void mu_spin_hint(void)
{
    __builtin_ia32_pause();
}

#elif defined(__aarch64__)

static inline long mu_syscall6(long n, long a, long b, long c, long d, long e,
                               long f)
{
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc #0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5)
                     : "memory");
    return x0;
}

/* tpidr_el0 holds the address of the thread descriptor. */
static inline void *mu_tp_get(void)
{
    void *p;
    __asm__("mrs %0, tpidr_el0" : "=r"(p));
    return p;
}

static inline void mu_spin_hint(void)
{
    __asm__ volatile("yield" ::: "memory");
}

#else
#error "MuThread supports Linux on x86-64 and arm64 only"
#endif

#define mu_syscall0(n) mu_syscall6(n, 0, 0, 0, 0, 0, 0)
#define mu_syscall1(n, a) mu_syscall6(n, (long) (a), 0, 0, 0, 0, 0)
#define mu_syscall2(n, a, b) mu_syscall6(n, (long) (a), (long) (b), 0, 0, 0, 0)
#define mu_syscall3(n, a, b, c) \
    mu_syscall6(n, (long) (a), (long) (b), (long) (c), 0, 0, 0)
#define mu_syscall4(n, a, b, c, d) \
    mu_syscall6(n, (long) (a), (long) (b), (long) (c), (long) (d), 0, 0)
#define mu_syscall5(n, a, b, c, d, e)                                     \
    mu_syscall6(n, (long) (a), (long) (b), (long) (c), (long) (d), (long) (e), \
                0)
