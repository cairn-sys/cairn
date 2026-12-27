/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* Two logs that agree on one entry agree on everything before it, and an entry
 * that was decided is in the log of every later leader. */

/* The first leader keeps two entries to itself. Others take their places, and
 * the leader after that begins behind them. The places match by then, but the
 * entries do not. */
static void entries_match_by_position_and_term(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster);
    unsigned second;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, (first + 1) % 3);
    cairn_sim_disconnect(cluster, (first + 2) % 3);
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_off(cluster, first);
    cairn_sim_run_for(cluster, 10); /* nothing it sent may still arrive */
    cairn_sim_connect(cluster, (first + 1) % 3);
    cairn_sim_connect(cluster, (first + 2) % 3);
    second = cairn_sim_wait_for_another_leader(cluster, first);
    cairn_sim_append_until_written(cluster, second);
    cairn_sim_wait_until_applied(cluster, second);
    cairn_sim_transfer(cluster, 3 - first - second);
    cairn_sim_power_on(cluster, first);
    cairn_sim_recover(cluster);
}

/* An entry of an older term reaches a majority, but another server still has a
 * newer entry for the same place and can win the next election. The entry is
 * not committed yet, however many copies there are. The leader fails as soon
 * as it applies something. */
static void copies_do_not_commit_an_older_term(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster);
    unsigned second;
    unsigned third;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    for (unsigned server = 0; server < 3; server++) {
        if (server != first) {
            cairn_sim_disconnect(cluster, server);
        }
    }
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_off(cluster, first);
    cairn_sim_run_for(cluster, 10); /* nothing it sent may still arrive */

    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_connect(cluster, server);
    }
    second = cairn_sim_wait_for_leader(cluster);
    third = 3 - first - second;
    cairn_sim_disconnect(cluster, third);
    cairn_sim_append_until_written(cluster, second);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_off(cluster, second);
    cairn_sim_run_for(cluster, 10);

    cairn_sim_connect(cluster, third);
    cairn_sim_power_on(cluster, first);
    if (cairn_sim_wait_for_leader(cluster) == first) {
        cairn_sim_wait_until_applied(cluster, first);
        cairn_sim_disconnect(cluster, third); /* loses what is on its way */
        cairn_sim_power_off(cluster, first);
        cairn_sim_run_for(cluster, 10);
        cairn_sim_connect(cluster, third);
        cairn_sim_power_on(cluster, second);
        cairn_sim_run_for(cluster, 200);
    }
    cairn_sim_recover(cluster);
}

/* Entries of an old leader are still on their way when the next one commits others at the same
 * places. They fit to what stood before, but they must not replace anything now. */
static void late_entries_replace_nothing(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_hold(cluster, old, (old + 1) % 3);
    cairn_sim_hold(cluster, old, (old + 2) % 3);
    cairn_sim_append_until_written(cluster, old);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_wait_for_another_leader(cluster, old);
    cairn_sim_append(cluster);
    cairn_sim_release(cluster);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_recover(cluster);
}

/* A server leads, loses its place, and leads again. Meanwhile others replaced three entries that
 * a follower had acknowledged to it. That acknowledgement arrives only now, and must not count
 * for the entries that stand there today. */
static void old_acknowledgement_does_not_count(struct cairn_sim *cluster, unsigned variant)
{
    unsigned a = cairn_sim_wait_for_leader(cluster);
    unsigned b = (a + 1) % 5, c = (a + 2) % 5, d = (a + 3) % 5, e = (a + 4) % 5;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, c);
    cairn_sim_disconnect(cluster, d);
    cairn_sim_disconnect(cluster, e);
    cairn_sim_append_until_written(cluster, a);
    cairn_sim_append_until_written(cluster, a);
    cairn_sim_compact(cluster); /* the third entry */
    cairn_sim_run_for(cluster, 6 + variant);
    cairn_sim_hold(cluster, a, b); /* the acknowledgement is on its way */
    cairn_sim_run_for(cluster, 10);
    cairn_sim_disconnect(cluster, a);
    cairn_sim_disconnect(cluster, b);
    cairn_sim_connect(cluster, c);
    cairn_sim_connect(cluster, d);
    cairn_sim_connect(cluster, e);
    cairn_sim_wait_for_another_leader(cluster, a);
    cairn_sim_connect(cluster, a);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_transfer(cluster, a);
    cairn_sim_run_for(cluster, 20);
    cairn_sim_power_off(cluster, b);
    cairn_sim_power_off(cluster, d);
    cairn_sim_power_off(cluster, e);
    cairn_sim_append_until_written(cluster, a);
    cairn_sim_run_for(cluster, 8);
    cairn_sim_connect(cluster, b);
    cairn_sim_release(cluster);
    cairn_sim_run_for(cluster, 15);
    cairn_sim_power_off(cluster, a);
    cairn_sim_power_off(cluster, c);
    cairn_sim_power_on(cluster, b);
    cairn_sim_power_on(cluster, d);
    cairn_sim_power_on(cluster, e);
    cairn_sim_run_for(cluster, 400);
    cairn_sim_recover(cluster);
}

static const struct test replication_tests[] = {
    {"late_entries_replace_nothing",
     {.servers = 3},
     .script = late_entries_replace_nothing,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_LATE_MESSAGE | CAIRN_SIM_SAW_NEW_LEADER},

    {"old_acknowledgement_does_not_count",
     {.servers = 5},
     .script = old_acknowledgement_does_not_count,
     .variants = 12,
     .situation = CAIRN_SIM_SAW_LATE_MESSAGE},

    {"entries_match_by_position_and_term",
     {.servers = 3},
     .script = entries_match_by_position_and_term,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_TRANSFER},

    {"copies_do_not_commit_an_older_term",
     {.servers = 3},
     .script = copies_do_not_commit_an_older_term,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    /* The same at random. */
    {"older_term_commits_through_a_newer_entry",
     {.servers = 3,
      .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_CLOCK_JUMP},
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_TORN_WRITE},

    /* A follower may have entries that the leader has not compared yet. */
    {"follower_commits_only_compared_entries",
     {.servers = 3, .faults = CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_LOSS},
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_LATE_MESSAGE},

    /* An append that arrives late must not remove the entries after it. */
    {"late_append_keeps_the_log",
     {.servers = 3, .faults = CAIRN_SIM_DELAY | CAIRN_SIM_CUT},
     .situation = CAIRN_SIM_SAW_LATE_MESSAGE | CAIRN_SIM_SAW_NEW_LEADER},
};

const struct suite replication_suite = SUITE(replication);
