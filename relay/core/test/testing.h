/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A minimal test harness: no dependencies, failures report file and line, exit status for ctest. */
#ifndef TESTING_H
#define TESTING_H

#include <math.h>
#include <stdio.h>

static int testing_checks;
static int testing_failures;

#define CHECK(cond)                                                                    \
    do {                                                                               \
        testing_checks++;                                                              \
        if (!(cond)) {                                                                 \
            testing_failures++;                                                        \
            fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);          \
        }                                                                              \
    } while (0)

#define CHECK_NEAR(actual, expected, tolerance)                                        \
    do {                                                                               \
        const double a_ = (actual);                                                    \
        const double e_ = (expected);                                                  \
        const double t_ = (tolerance);                                                 \
        testing_checks++;                                                              \
        if (!(fabs(a_ - e_) <= t_)) {                                                  \
            testing_failures++;                                                        \
            fprintf(stderr, "  FAIL %s:%d: %s = %.9g, expected %.9g +- %.3g\n",        \
                    __FILE__, __LINE__, #actual, a_, e_, t_);                          \
        }                                                                              \
    } while (0)

#define CHECK_EQ(actual, expected)                                                     \
    do {                                                                               \
        const long long a_ = (long long)(actual);                                      \
        const long long e_ = (long long)(expected);                                    \
        testing_checks++;                                                              \
        if (a_ != e_) {                                                                \
            testing_failures++;                                                        \
            fprintf(stderr, "  FAIL %s:%d: %s = %lld, expected %lld\n",                \
                    __FILE__, __LINE__, #actual, a_, e_);                              \
        }                                                                              \
    } while (0)

static inline int testing_finish(const char *suite)
{
    printf("%s: %d checks, %d failed\n", suite, testing_checks, testing_failures);
    return testing_failures == 0 ? 0 : 1;
}

#endif /* TESTING_H */
