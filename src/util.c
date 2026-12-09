/* Utilities usable in native mode, where no C library is linked: formatted
 * output, time, sleeping and memory allocation.
 */

#include <stdarg.h>

#include "internal.h"

#if defined(MUTHREAD_HOSTED)
#include <stdlib.h>
#else
#include <linux/mman.h>
#endif

/* Kernel ABI values, defined here to avoid mixing kernel and C library
 * headers in hosted mode. struct mu_timespec matches the 64-bit kernel's
 * struct __kernel_timespec.
 */
#define MU_CLOCK_MONOTONIC 1
#define MU_TIMER_ABSTIME 1

struct mu_timespec {
    long long tv_sec;
    long long tv_nsec;
};

struct buf {
    char data[1024];
    size_t len;
};

static void put(struct buf *b, char c)
{
    if (b->len < sizeof(b->data))
        b->data[b->len++] = c;
}

static void put_str(struct buf *b, const char *s)
{
    if (!s)
        s = "(null)";
    while (*s)
        put(b, *s++);
}

struct spec {
    int width;
    bool left; /* '-' flag */
    bool zero; /* '0' flag */
};

static void pad(struct buf *b, int n, char c)
{
    while (n-- > 0)
        put(b, c);
}

static void put_num(struct buf *b, unsigned long long v, unsigned base,
                    bool negative, struct spec sp)
{
    char tmp[24];
    int n = 0;
    do {
        tmp[n++] = "0123456789abcdef"[v % base];
        v /= base;
    } while (v);
    int len = n + negative;
    if (!sp.left && !sp.zero)
        pad(b, sp.width - len, ' ');
    if (negative)
        put(b, '-');
    if (!sp.left && sp.zero)
        pad(b, sp.width - len, '0');
    while (n)
        put(b, tmp[--n]);
    if (sp.left)
        pad(b, sp.width - len, ' ');
}

static void put_padded_str(struct buf *b, const char *s, struct spec sp)
{
    if (!s)
        s = "(null)";
    int len = 0;
    while (s[len])
        len++;
    if (!sp.left)
        pad(b, sp.width - len, ' ');
    put_str(b, s);
    if (sp.left)
        pad(b, sp.width - len, ' ');
}

/* Supports %d %i %u %x %s %c %p %% with the '-' and '0' flags, a field
 * width, and the l and ll length modifiers. The
 * whole line is emitted with a single write(2), so lines printed by
 * concurrent threads do not interleave.
 */
int muprint(const char *fmt, ...)
{
    struct buf b = {.len = 0};
    va_list ap;
    va_start(ap, fmt);
    for (const char *p = fmt; *p; p++) {
        if (*p != '%') {
            put(&b, *p);
            continue;
        }
        struct spec sp = {0};
        for (p++; *p == '-' || *p == '0'; p++) {
            if (*p == '-')
                sp.left = true;
            else
                sp.zero = true;
        }
        while (*p >= '0' && *p <= '9')
            sp.width = sp.width * 10 + (*p++ - '0');
        int lng = 0;
        while (*p == 'l') {
            lng++;
            p++;
        }
        switch (*p) {
        case 'd':
        case 'i': {
            long long v = lng >= 2   ? va_arg(ap, long long)
                          : lng == 1 ? va_arg(ap, long)
                                     : va_arg(ap, int);
            put_num(&b, v < 0 ? 0ULL - (unsigned long long) v
                              : (unsigned long long) v,
                    10, v < 0, sp);
            break;
        }
        case 'u':
        case 'x': {
            unsigned long long v = lng >= 2   ? va_arg(ap, unsigned long long)
                                   : lng == 1 ? va_arg(ap, unsigned long)
                                              : va_arg(ap, unsigned);
            put_num(&b, v, *p == 'x' ? 16 : 10, false, sp);
            break;
        }
        case 'p':
            put_str(&b, "0x");
            put_num(&b, (uintptr_t) va_arg(ap, void *), 16, false,
                    (struct spec){0});
            break;
        case 's':
            put_padded_str(&b, va_arg(ap, const char *), sp);
            break;
        case 'c':
            put(&b, (char) va_arg(ap, int));
            break;
        case '%':
            put(&b, '%');
            break;
        case '\0':
            p--;
            break;
        default:
            put(&b, '%');
            put(&b, *p);
            break;
        }
    }
    va_end(ap);
    mu_syscall3(__NR_write, 1, b.data, b.len);
    return (int) b.len;
}

uint64_t mutime_ns(void)
{
    struct mu_timespec ts;
    mu_syscall2(__NR_clock_gettime, MU_CLOCK_MONOTONIC, &ts);
    return (uint64_t) ts.tv_sec * 1000000000u + (uint64_t) ts.tv_nsec;
}

void musleep_until(uint64_t deadline_ns)
{
    struct mu_timespec ts = {.tv_sec = (long long) (deadline_ns / 1000000000u),
                             .tv_nsec = (long long) (deadline_ns % 1000000000u)};
    while (mu_syscall4(__NR_clock_nanosleep, MU_CLOCK_MONOTONIC, MU_TIMER_ABSTIME,
                       &ts, NULL) == -EINTR)
        ;
}

void musleep_ns(uint64_t ns)
{
    musleep_until(mutime_ns() + ns);
}

#if defined(MUTHREAD_HOSTED)

void *mumalloc(size_t size)
{
    return malloc(size);
}

void mufree(void *ptr)
{
    free(ptr);
}

#else

/* Each allocation is its own anonymous mapping. The 16-byte header keeps the
 * mapping size and preserves 16-byte alignment of the returned block.
 */
void *mumalloc(size_t size)
{
    if (size > (size_t) -1 - 16 - 4095)
        return NULL;
    size_t total = (size + 16 + 4095) & ~(size_t) 4095;
    long p = mu_syscall6(__NR_mmap, 0, total, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p < 0 && p > -4096)
        return NULL;
    *(size_t *) p = total;
    return (char *) p + 16;
}

void mufree(void *ptr)
{
    if (!ptr)
        return;
    char *base = (char *) ptr - 16;
    mu_syscall2(__NR_munmap, base, *(size_t *) base);
}

#endif
