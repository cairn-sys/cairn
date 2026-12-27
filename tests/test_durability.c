/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* What was answered is on disk at a majority, and only a finished sync puts it
 * there. */

static void answered_append_survives_a_restart_of_all(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_append(cluster);
    if (variant) {
        cairn_sim_compact(cluster);
    }
    cairn_sim_restart(cluster);
    cairn_sim_expect_length(cluster, 1);
    cairn_sim_recover(cluster);
}

/* A sync fails, and the process starts again. It reads the command, or the
 * snapshot in every other run, from the page cache, and the system calls the page clean, so no
 * later sync writes it. The server has to write what it read once more before it relies on it. */
static void restarted_server_writes_again(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned failed = (leader + 1) % 3;
    unsigned behind = (leader + 2) % 3;

    for (unsigned i = 0; i <= variant; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, behind);
    if (variant % 2 == 0) {
        cairn_sim_fail_next_sync(cluster, failed);
        cairn_sim_append(cluster);
    } else {
        cairn_sim_append(cluster);
        cairn_sim_run_for(cluster, 50);
        cairn_sim_fail_next_sync(cluster, failed);
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, 50);
    }
    cairn_sim_power_off(cluster, failed);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_connect(cluster, behind);
    cairn_sim_power_on(cluster, failed);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_append_until_written(cluster, failed);
    cairn_sim_append_until_written(cluster, behind);
    cairn_sim_run_for(cluster, 1000);
    cairn_sim_recover(cluster);
}

/* While an old leader syncs the new term, the new leader puts other entries in the place of its
 * last two. When that sync is over, only the old ones are on disk. If it acknowledged the new
 * ones then, one of them would be committed with a single copy. */
static void sync_covers_only_what_was_written_before(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);
    unsigned leader, other;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_hold(cluster, old, (old + 1) % 3);
    cairn_sim_hold(cluster, old, (old + 2) % 3);
    cairn_sim_append_until_written(cluster, old);
    cairn_sim_append_until_written(cluster, old);
    cairn_sim_run_for(cluster, 10);
    leader = cairn_sim_wait_for_another_leader(cluster, old);
    other = 3 - old - leader;
    cairn_sim_run_for(cluster, 30);
    cairn_sim_slow_down(cluster, old);
    cairn_sim_slow_down(cluster, other);
    cairn_sim_release(cluster);
    cairn_sim_append(cluster);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
    }
    cairn_sim_power_on(cluster, old);
    cairn_sim_power_on(cluster, other);
    cairn_sim_run_for(cluster, 3000);
    cairn_sim_recover(cluster);
}

static const struct test durability_tests[] = {
    {"sync_covers_only_what_was_written_before",
     {.servers = 3},
     .script = sync_covers_only_what_was_written_before,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    {"answered_append_survives_a_restart_of_all",
     {.servers = 3},
     .script = answered_append_survives_a_restart_of_all,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_ALL_DOWN},

    {"answered_append_survives_a_blackout",
     {.servers = 3, .faults = CAIRN_SIM_BLACKOUT | CAIRN_SIM_SLOW_DISK},
     .situation = CAIRN_SIM_SAW_ALL_DOWN | CAIRN_SIM_SAW_TORN_WRITE},

    /* What a restarted process reads may be in the page cache only. */
    {"page_cache_is_not_durable",
     {.servers = 3, .faults = CAIRN_SIM_KILL | CAIRN_SIM_BLACKOUT | CAIRN_SIM_SLOW_DISK},
     .situation = CAIRN_SIM_SAW_UNSYNCED_RESTART | CAIRN_SIM_SAW_ALL_DOWN},

    {"restarted_server_writes_again",
     {.servers = 3},
     .script = restarted_server_writes_again,
     .variants = 6,
     .situation = CAIRN_SIM_SAW_FAILED_SYNC},

    /* The sync after a failed one succeeds, but the data is gone. */
    {"failed_sync_is_not_retried",
     {.servers = 3, .faults = CAIRN_SIM_FAILED_SYNC | CAIRN_SIM_BLACKOUT},
     .situation = CAIRN_SIM_SAW_FAILED_SYNC | CAIRN_SIM_SAW_ALL_DOWN},

    {"torn_record_is_not_used",
     {.servers = 3, .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_BLACKOUT | CAIRN_SIM_SLOW_DISK},
     .situation = CAIRN_SIM_SAW_TORN_WRITE},

    /* Records behind a torn one must stay dead when new ones take its place. */
    {"overwritten_records_stay_dead",
     {.servers = 3,
      .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_CUT | CAIRN_SIM_CLOCK_JUMP | CAIRN_SIM_SLOW_DISK},
     .situation = CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_NEW_LEADER},
};

const struct suite durability_suite = SUITE(durability);
