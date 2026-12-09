/* Helpers shared by the tests. Tests use only muthread.h so that they build in
 * native and hosted modes alike.
 */

#pragma once

#include <stdatomic.h>

#include "muthread.h"

#define EXIT_SKIP 77

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            muprint("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define CHECK_EQ(a, b)                                                    \
    do {                                                                  \
        long long a_ = (long long) (a), b_ = (long long) (b);             \
        if (a_ != b_) {                                                   \
            muprint("FAIL %s:%d: %s == %lld, expected %lld\n", __FILE__,  \
                    __LINE__, #a, a_, b_);                                \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static inline int report(const char *name)
{
    muprint("%s: %s\n", name, failures ? "FAIL" : "PASS");
    return failures ? 1 : 0;
}
