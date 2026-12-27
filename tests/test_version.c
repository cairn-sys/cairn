/* SPDX-License-Identifier: Apache-2.0 */
#include "cairn/replica.h"
#include "test.h"

/* While a cluster is upgraded, servers of two versions work together. The new version is used
 * once every member knows it, from one place in the log on. */

static void restart_with(struct cairn_sim *cluster, unsigned server, unsigned version)
{
    cairn_sim_power_off(cluster, server);
    cairn_sim_set_version(cluster, server, version);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_on(cluster, server);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
}

static void expect_version(struct cairn_sim *cluster, unsigned version, const char *otherwise)
{
    for (unsigned i = 0; i < 1000 && !cairn_sim_version_is(cluster, version); i++) {
        cairn_sim_run_for(cluster, 1);
    }
    cairn_sim_expect(cluster, cairn_sim_version_is(cluster, version), otherwise);
}

static void servers_are_upgraded_one_by_one(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster) + variant;

    cairn_sim_append(cluster);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_expect(cluster, cairn_sim_version_is(cluster, 1),
                         "a new version is in use before every member knows it");
        restart_with(cluster, (first + i) % 3, 2);
    }
    expect_version(cluster, 2, "every member knows a new version, but it is not used");
    cairn_sim_expect_length(cluster, 4);
    cairn_sim_recover(cluster);
}

/* As long as one member is old, the others can go back. */
static void upgrade_can_be_undone(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster) + variant;

    restart_with(cluster, first % 3, 2);
    restart_with(cluster, (first + 1) % 3, 2);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 50);
    restart_with(cluster, first % 3, 1);
    restart_with(cluster, (first + 1) % 3, 1);
    cairn_sim_expect(cluster, cairn_sim_version_is(cluster, 1), "the old version is not in use");
    cairn_sim_expect_length(cluster, 4);
    cairn_sim_recover(cluster);
}

/* After that an old server would misread what is on its disk. In every other run the change of
 * the version is part of a snapshot by then. */
static void newer_storage_is_not_opened(struct cairn_sim *cluster, unsigned variant)
{
    unsigned server = (cairn_sim_wait_for_leader(cluster) + variant / 2) % 3;

    expect_version(cluster, 2, "every member knows a new version, but it is not used");
    cairn_sim_append(cluster);
    if (variant % 2 == 1) {
        cairn_sim_compact(cluster);
    }
    cairn_sim_run_for(cluster, 100);
    cairn_sim_power_off(cluster, server);
    cairn_sim_set_version(cluster, server, 1);
    cairn_sim_expect(cluster, !cairn_sim_opens(cluster, server),
                     "a server opened storage of a version that it does not know");
    cairn_sim_set_version(cluster, server, 2);
    cairn_sim_power_on(cluster, server);
    cairn_sim_recover(cluster);
}

/* A server that cannot read the log would count as a member and never help. */
static void old_server_is_not_added(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader;

    cairn_sim_power_off(cluster, 3);
    cairn_sim_set_version(cluster, 3, 1);
    cairn_sim_power_on(cluster, 3);
    leader = cairn_sim_wait_for_leader(cluster);
    for (unsigned i = 0; i < 100 && !cairn_sim_saw(cluster, CAIRN_SIM_SAW_NEW_VERSION); i++) {
        cairn_sim_run_for(cluster, 10);
    }
    for (unsigned i = 0; i < 50; i++) {
        cairn_sim_ask_for_members(cluster, leader, 0xf);
        cairn_sim_run_for(cluster, 10);
    }
    cairn_sim_expect(cluster, !cairn_sim_saw(cluster, CAIRN_SIM_SAW_MEMBERS_CHANGE),
                     "a server was added that does not know the version in use");
    cairn_sim_power_off(cluster, 3);
    cairn_sim_set_version(cluster, 3, 2);
    cairn_sim_power_on(cluster, 3);
    cairn_sim_change_members(cluster, 0xf);
    cairn_sim_recover(cluster);
}

static const struct test version_tests[] = {
    {"servers_are_upgraded_one_by_one",
     {.servers = 3, .version = 1},
     .script = servers_are_upgraded_one_by_one,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_TWO_VERSIONS | CAIRN_SIM_SAW_NEW_VERSION},

    {"upgrade_can_be_undone",
     {.servers = 3, .version = 1},
     .script = upgrade_can_be_undone,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_TWO_VERSIONS},

    {"newer_storage_is_not_opened",
     {.servers = 3},
     .script = newer_storage_is_not_opened,
     .variants = 6,
     .situation = CAIRN_SIM_SAW_NEW_VERSION},

    {"old_server_is_not_added",
     {.servers = 4, .members = 3},
     .script = old_server_is_not_added,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_VERSION},

    {"servers_are_upgraded_while_others_fail",
     {.servers = 5,
      .version = 1,
      .faults = CAIRN_SIM_UPGRADE | CAIRN_SIM_POWER_LOSS | CAIRN_SIM_KILL | CAIRN_SIM_CUT |
                CAIRN_SIM_DELAY | CAIRN_SIM_SNAPSHOT},
     .situation =
         CAIRN_SIM_SAW_TWO_VERSIONS | CAIRN_SIM_SAW_NEW_VERSION | CAIRN_SIM_SAW_NEW_LEADER},
};

const struct suite version_suite = SUITE(version);
