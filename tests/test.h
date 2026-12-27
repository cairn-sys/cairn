/* SPDX-License-Identifier: Apache-2.0 */
#ifndef TEST_H
#define TEST_H

#include "cairn/sim.h"

#include <stddef.h>

struct test {
    const char *name;
    struct cairn_sim_options options;

    /* Without a script, the faults of the cluster strike at random. */
    void (*script)(struct cairn_sim *cluster, unsigned variant);
    unsigned variants;

    /* What the test is about, as CAIRN_SIM_SAW bits. Each must occur in some of
     * the runs, or the test has not tested anything. */
    unsigned situation;
};

/* Runs a test once. A script goes through its variants as the seed grows. */
struct cairn_sim_result test_run(const struct test *test, uint64_t seed, FILE *log);

struct suite {
    const char *name;
    const struct test *tests;
    size_t count;
};

#define SUITE(name) {#name, name##_tests, sizeof(name##_tests) / sizeof(name##_tests[0])}

/* From the simplest rule to the hardest ones. */
extern const struct suite interface_suite;
extern const struct suite log_suite;
extern const struct suite quorum_suite;
extern const struct suite election_suite;
extern const struct suite replication_suite;
extern const struct suite session_suite;
extern const struct suite read_suite;
extern const struct suite message_suite;
extern const struct suite durability_suite;
extern const struct suite snapshot_suite;
extern const struct suite membership_suite;
extern const struct suite damage_suite;
extern const struct suite disk_loss_suite;
extern const struct suite space_suite;
extern const struct suite state_suite;
extern const struct suite version_suite;
extern const struct suite mixed_suite;

#endif
