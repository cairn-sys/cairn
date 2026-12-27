/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A snapshot stands for the entries it replaces. Nothing else may change. */

/* One server misses entries that the others have already replaced. */
static void server_that_fell_behind_catches_up(struct cairn_sim *cluster, unsigned variant)
{
    unsigned behind = (cairn_sim_wait_for_leader(cluster) + 1) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, behind);
    for (unsigned i = 0; i < 8; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 50);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_connect(cluster, behind);
    cairn_sim_recover(cluster);
    cairn_sim_expect(cluster, cairn_sim_saw(cluster, CAIRN_SIM_SAW_SNAPSHOT_SENT),
                     "the server caught up without the snapshot that it needs");
}

/* One server takes a snapshot, restarts and writes on, until its storage has
 * been used more than once. It has no other server to help it, so it must not
 * write over anything it needs. */
static void snapshot_is_not_overwritten(struct cairn_sim *cluster, unsigned variant)
{
    for (unsigned length = 1; length <= 100; length++) {
        cairn_sim_append(cluster);
        if (length % 2 == 0) {
            cairn_sim_compact(cluster);
        }
        cairn_sim_run_for(cluster, 20);
        cairn_sim_restart(cluster);
        cairn_sim_expect_length(cluster, length);
    }
    cairn_sim_recover(cluster);
}

/* The power fails while the only server writes a snapshot. The entries that it was
 * to replace are still there, and have to do. */
static void torn_snapshot_is_not_used(struct cairn_sim *cluster, unsigned variant)
{
    for (unsigned length = 1; length <= 12; length++) {
        cairn_sim_append(cluster);
        cairn_sim_run_for(cluster, 20);
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, (variant + length) % 4);
        cairn_sim_restart(cluster);
        cairn_sim_expect_length(cluster, length);
    }
    cairn_sim_recover(cluster);
}

static const struct test snapshot_tests[] = {
    {"torn_snapshot_is_not_used",
     {.servers = 1},
     .script = torn_snapshot_is_not_used,
     .variants = 4,
     .situation = CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"snapshot_is_not_overwritten",
     {.servers = 1, .faults = CAIRN_SIM_SMALL_DISK},
     .script = snapshot_is_not_overwritten,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_SNAPSHOT_READ | CAIRN_SIM_SAW_SPACE_REUSED},

    {"server_that_fell_behind_catches_up",
     {.servers = 3},
     .script = server_that_fell_behind_catches_up,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_SNAPSHOT_SENT},

    {"snapshot_replaces_a_conflicting_log",
     {.servers = 3, .faults = CAIRN_SIM_CUT | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_DELAY},
     .situation =
         CAIRN_SIM_SAW_SNAPSHOT_SENT | CAIRN_SIM_SAW_LATE_MESSAGE | CAIRN_SIM_SAW_NEW_LEADER},
};

const struct suite snapshot_suite = SUITE(snapshot);
