/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * A minimal harness for the host tests (make test). Each test program includes the source
 * file it tests, so it can reach static functions, and defines main() with RUN() lines.
 */
#ifndef DISC_TEST_H
#define DISC_TEST_H

#include <stdio.h>
#include <stdlib.h>

static int test_failures, test_checks;
static const char *test_name;

#define CHECK(cond)                                                                            \
    do {                                                                                       \
        test_checks++;                                                                         \
        if (!(cond)) {                                                                         \
            test_failures++;                                                                   \
            fprintf(stderr, "%s:%d: %s: CHECK(%s)\n", __FILE__, __LINE__, test_name, #cond);   \
        }                                                                                      \
    } while (0)

#define CHECK_EQ(a, b)                                                                         \
    do {                                                                                       \
        long long test_a = (long long)(a), test_b = (long long)(b);                            \
        test_checks++;                                                                         \
        if (test_a != test_b) {                                                                \
            test_failures++;                                                                   \
            fprintf(stderr, "%s:%d: %s: %s == %lld, expected %lld\n", __FILE__, __LINE__,      \
                    test_name, #a, test_a, test_b);                                            \
        }                                                                                      \
    } while (0)

#define RUN(test)                                                                              \
    do {                                                                                       \
        test_name = #test;                                                                     \
        test();                                                                                \
    } while (0)

static int test_report(const char *program)
{
    printf("%s: %d checks, %d failed\n", program, test_checks, test_failures);
    return test_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

#endif
