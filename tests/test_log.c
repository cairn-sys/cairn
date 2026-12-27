/* SPDX-License-Identifier: Apache-2.0 */
#include "cairn/replica.h"
#include "test.h"

/* The rule for one client that waits for every answer: the log is a sequence.
 * An append makes it one longer and answers the new length, a read answers the
 * length. Every other group keeps this rule while something goes wrong. */

static void empty_log_has_length_zero(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_expect_length(cluster, 0);
    cairn_sim_recover(cluster);
}

static void read_after_each_append(struct cairn_sim *cluster, unsigned variant)
{
    for (unsigned position = 1; position <= 3; position++) {
        cairn_sim_append(cluster);
        cairn_sim_expect_length(cluster, position);
    }
    cairn_sim_recover(cluster);
}

/* All servers stop and start again, before the first command and after each. */
static void restarts_change_nothing(struct cairn_sim *cluster, unsigned variant)
{
    for (unsigned length = 0; length < 4; length++) {
        cairn_sim_expect_length(cluster, length);
        cairn_sim_restart(cluster);
        cairn_sim_expect_length(cluster, length);
        cairn_sim_append(cluster);
    }
    cairn_sim_recover(cluster);
}

static void too_large_command_is_declined(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_append(cluster);
    cairn_sim_append_too_much(cluster);
    cairn_sim_append(cluster);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

static const struct test log_tests[] = {
    {"too_large_command_is_declined",
     {.servers = 3},
     .script = too_large_command_is_declined,
     .variants = 1},

    {"empty_log_has_length_zero",
     {.servers = 3},
     .script = empty_log_has_length_zero,
     .variants = 1},

    {"read_after_each_append", {.servers = 3}, .script = read_after_each_append, .variants = 1},

    {"empty_commands_count",
     {.servers = 3, .equal_commands = true},
     .script = read_after_each_append,
     .variants = 1},

    {"largest_commands_that_are_equal_all_count",
     {.servers = 3, .equal_commands = true, .command_size = 256},
     .script = read_after_each_append,
     .variants = 1},

    {"restarts_change_nothing",
     {.servers = 3},
     .script = restarts_change_nothing,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_ALL_DOWN},

    {"nothing_fails", {.servers = 3}},

    {"large_commands_count", {.servers = 3, .command_size = 4096, .command_max = 4096}},
};

const struct suite log_suite = SUITE(log);
