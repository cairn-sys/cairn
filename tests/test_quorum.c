/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A decision needs more than half of the members. Two such groups always share
 * a server, and one server fewer decides nothing. */

static void one_server_needs_nobody(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_append(cluster);
    cairn_sim_restart(cluster);
    cairn_sim_expect_length(cluster, 1);
    cairn_sim_recover(cluster);
}

/* The leader and just enough others can go on. With one server fewer they
 * cannot. */
static void smallest_majority_decides(struct cairn_sim *cluster, unsigned variant)
{
    unsigned servers = cairn_sim_servers(cluster);
    unsigned spare = (servers - 1) / 2;
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    for (unsigned i = 1; i <= spare; i++) {
        cairn_sim_disconnect(cluster, (leader + i) % servers);
    }
    cairn_sim_append(cluster);
    cairn_sim_expect_length(cluster, 1);
    cairn_sim_disconnect(cluster, (leader + spare + 1) % servers);
    cairn_sim_expect_no_append(cluster, leader, 200);
    cairn_sim_recover(cluster);
}

static const struct test quorum_tests[] = {
    {"one_server_needs_nobody", {.servers = 1}, .script = one_server_needs_nobody, .variants = 1},

    {"two_servers_need_both", {.servers = 2}, .script = smallest_majority_decides, .variants = 1},

    {"three_servers_need_two", {.servers = 3}, .script = smallest_majority_decides, .variants = 1},

    {"four_servers_need_three", {.servers = 4}, .script = smallest_majority_decides, .variants = 1},

    {"five_servers_need_three", {.servers = 5}, .script = smallest_majority_decides, .variants = 1},

    {"one_server_and_its_disk",
     {.servers = 1,
      .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_KILL | CAIRN_SIM_SLOW_DISK | CAIRN_SIM_SNAPSHOT},
     .situation = CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"halves_of_four_servers_wait",
     {.servers = 4, .faults = CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_POWER_LOSS},
     .situation = CAIRN_SIM_SAW_NEW_LEADER},
};

const struct suite quorum_suite = SUITE(quorum);
