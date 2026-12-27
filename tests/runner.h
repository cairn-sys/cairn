/* SPDX-License-Identifier: Apache-2.0 */
#ifndef TEST_RUNNER_H
#define TEST_RUNNER_H

#include "test.h"

#include <stdint.h>

struct runner_options {
    unsigned jobs;       /* processes at a time */
    unsigned time_limit; /* seconds for one seed, 0 for none */
    uint64_t first_seed;
    uint64_t seeds;
};

struct runner_result {
    bool failed;
    uint64_t seed; /* the lowest one that failed */
    char error[128];
    bool unreached; /* no single run failed, but none was to the point */
};

/* Called for each test, in order, as soon as its result is known. */
typedef void (*runner_report)(void *context, size_t test, const struct runner_result *result);

/* Runs tests in processes of their own, so that a crash or an endless loop
 * counts as a failure of one test. The results do not depend on jobs. */
void runner_run(const struct test *const *tests, size_t count, const struct runner_options *options,
                runner_report report, void *context);

#endif
