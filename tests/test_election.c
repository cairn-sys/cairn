/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A term has one leader at most, and a cluster that can talk gets one. */

/* The simplest failure of all. */
static void failed_leader_is_replaced(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_wait_for_another_leader(cluster, leader);
    cairn_sim_append(cluster);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* With nothing to do, a leader only has to be heard. */
static void idle_cluster_is_quiet(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    uint64_t messages;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 200);
    messages = cairn_sim_messages(cluster);
    cairn_sim_run_for(cluster, 800); /* 100 heartbeats, each sent twice and answered twice */
    cairn_sim_expect(cluster, cairn_sim_messages(cluster) - messages <= 2 * 400,
                     "an idle cluster sends far more than heartbeats");
    cairn_sim_expect(cluster, cairn_sim_wait_for_leader(cluster) == leader,
                     "an idle cluster changed its leader");
    cairn_sim_recover(cluster);
}

/* The followers still hear their leader, but it does not hear them. Nothing
 * can commit until it makes way for another one. */
static void unheard_leader_steps_down(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    for (unsigned i = 1; i < 5; i++) {
        cairn_sim_cut(cluster, (leader + i) % 5, leader);
    }
    cairn_sim_wait_for_another_leader(cluster, leader);
    cairn_sim_append(cluster);
    cairn_sim_recover(cluster);
}

/* Two servers of five no longer hear the leader. They may still reach the
 * others, or hear nobody at all. Either way the majority has its leader. */
static void unreachable_servers_do_not_depose_a_leader(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned next;

    cairn_sim_append(cluster);
    for (unsigned from = 0; from < 5; from++) {
        if (from == leader || variant == 1) {
            cairn_sim_cut(cluster, from, (leader + 1) % 5);
            cairn_sim_cut(cluster, from, (leader + 2) % 5);
        }
    }
    for (unsigned i = 0; i < 50; i++) {
        cairn_sim_run_for(cluster, 20);
        next = cairn_sim_wait_for_leader(cluster);
        cairn_sim_expect(cluster, next == leader, "servers out of reach replaced the leader");
    }
    cairn_sim_append(cluster);
    cairn_sim_recover(cluster);
}

/* Two servers stand in the same term and one of them wins. It loses power, and
 * then the request of the other one arrives. The winner must remember that it
 * voted for itself, or the term gets a second leader. */
static void winner_does_not_vote_again(struct cairn_sim *cluster, unsigned variant)
{
    unsigned a = variant % 3;
    unsigned b = (variant + 1) % 3;
    unsigned winner;

    cairn_sim_hold(cluster, a, b);
    winner = cairn_sim_wait_for_leader(cluster);
    cairn_sim_power_off(cluster, winner);
    cairn_sim_run_for(cluster, 1);
    cairn_sim_power_on(cluster, winner);
    cairn_sim_run_for(cluster, 5);
    cairn_sim_release(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_recover(cluster);
}

/* A leader hears of a newer term first from the leader of that term, and gets
 * a command before its clock moves again. An entry with the newer term would
 * clash with the one that the new leader has at the same place. */
static void newer_term_ends_leadership(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_stop_clock(cluster, old);
    cairn_sim_disconnect(cluster, old);
    cairn_sim_wait_for_another_leader(cluster, old);
    cairn_sim_run_for(cluster, 20);
    cairn_sim_connect(cluster, old);
    cairn_sim_run_for(cluster, 5 + variant);
    cairn_sim_append_until_written(cluster, old);
    cairn_sim_start_clock(cluster, old);
    cairn_sim_recover(cluster);
}

/* The first leader keeps two entries to itself. The second one commits as
 * many, and stops before the third server hears that they are committed. The
 * two logs that are left have the same length, so only the terms of their last
 * entries tell which one must win. */
static void log_is_ranked_by_last_entry(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster);
    unsigned second;
    unsigned third;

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
    third = 3 - first - second;
    cairn_sim_wait_until_applied(cluster, second);
    cairn_sim_disconnect(cluster, second); /* loses what is on its way */
    cairn_sim_power_off(cluster, second);
    cairn_sim_power_on(cluster, first);
    cairn_sim_run_for(cluster, 45);
    cairn_sim_stop_clock(cluster, third); /* so that only the first one stands */
    cairn_sim_run_for(cluster, 300);
    cairn_sim_start_clock(cluster, third);
    cairn_sim_recover(cluster);
}

static void transfer_reaches_the_chosen_server(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_wait_for_leader(cluster);
    cairn_sim_append(cluster);
    for (unsigned i = 0; i < 5; i++) {
        cairn_sim_transfer(cluster, (variant + 2 * i) % 5);
        cairn_sim_append(cluster);
    }
    cairn_sim_recover(cluster);
}

static const struct test election_tests[] = {
    {"failed_leader_is_replaced",
     {.servers = 3},
     .script = failed_leader_is_replaced,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    {"idle_cluster_is_quiet", {.servers = 3}, .script = idle_cluster_is_quiet, .variants = 1},

    {"unheard_leader_steps_down",
     {.servers = 5},
     .script = unheard_leader_steps_down,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    {"unreachable_servers_do_not_depose_a_leader",
     {.servers = 5},
     .script = unreachable_servers_do_not_depose_a_leader,
     .variants = 2},

    {"winner_does_not_vote_again",
     {.servers = 3},
     .script = winner_does_not_vote_again,
     .variants = 3},

    {"newer_term_ends_leadership",
     {.servers = 3},
     .script = newer_term_ends_leadership,
     .variants = 8,
     .situation = CAIRN_SIM_SAW_TWO_LEADERS},

    {"log_is_ranked_by_last_entry",
     {.servers = 3},
     .script = log_is_ranked_by_last_entry,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    {"transfer_reaches_the_chosen_server",
     {.servers = 5},
     .script = transfer_reaches_the_chosen_server,
     .variants = 5,
     .situation = CAIRN_SIM_SAW_TRANSFER},

    {"restarted_followers_elect_a_leader",
     {.servers = 3, .faults = CAIRN_SIM_BLACKOUT | CAIRN_SIM_POWER_LOSS},
     .situation = CAIRN_SIM_SAW_ALL_DOWN | CAIRN_SIM_SAW_NEW_LEADER},

    /* A server that voted in a term must not follow the leader of an older one. */
    {"older_leader_is_ignored",
     {.servers = 3, .faults = CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_PAUSE},
     .situation = CAIRN_SIM_SAW_TWO_LEADERS | CAIRN_SIM_SAW_LATE_MESSAGE},

    {"leaders_come_and_go",
     {.servers = 3, .faults = CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_POWER_LOSS},
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_TORN_WRITE},

    /* A candidate asks, and a voter answers, only after its own sync. */
    {"votes_are_durable_before_they_are_sent",
     {.servers = 3,
      .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_BLACKOUT | CAIRN_SIM_CUT | CAIRN_SIM_SLOW_DISK},
     .situation = CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_NEW_LEADER},

    /* A new term must not reach the disk together with an old vote. */
    {"term_and_vote_change_together",
     {.servers = 3,
      .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_CLOCK_JUMP |
                CAIRN_SIM_SLOW_DISK},
     .situation = CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_LATE_MESSAGE},

    /* Whatever other links are down. */
    {"connected_majority_keeps_a_leader", {.servers = 5, .faults = CAIRN_SIM_PARTIAL_CUT}},

    /* A leader must serve clients again after a transfer that failed. */
    {"failed_transfer_leaves_a_working_leader",
     {.servers = 3, .faults = CAIRN_SIM_TRANSFER | CAIRN_SIM_CUT | CAIRN_SIM_PAUSE},
     .situation = CAIRN_SIM_SAW_TRANSFER | CAIRN_SIM_SAW_NEW_LEADER},
};

const struct suite election_suite = SUITE(election);
