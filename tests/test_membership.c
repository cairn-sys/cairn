/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A majority of the old members and one of the new members share a server. That
 * holds for one server more or fewer, and for one change at a time. */

static void ask_until_done(struct cairn_sim *cluster, uint32_t members, uint64_t length)
{
    cairn_sim_change_members(cluster, members);
    cairn_sim_append(cluster);
    cairn_sim_expect_length(cluster, length);
}

/* The leader may first have to ask a new server what it knows, and decline until then. */
static void ask_for(struct cairn_sim *cluster, unsigned leader, uint32_t members)
{
    cairn_sim_ask_for_members(cluster, leader, members);
    cairn_sim_run_for(cluster, 15);
    cairn_sim_ask_for_members(cluster, leader, members);
}

static void follower_is_removed(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned removed = (leader + 1 + variant) % 3;

    cairn_sim_append(cluster);
    ask_until_done(cluster, 7u & ~(1u << removed), 2);
    cairn_sim_power_off(cluster, removed);
    cairn_sim_append(cluster);
    cairn_sim_expect_length(cluster, 3);
    cairn_sim_recover(cluster);
}

static void server_joins_and_the_leader_goes(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_change_members(cluster, 0xf);
    cairn_sim_change_members(cluster, 0xf & ~(1u << leader));
    cairn_sim_disconnect(cluster, leader);
    cairn_sim_append(cluster);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* Down to one server and up again. The leader goes first each time. */
static void members_shrink_to_one_and_grow(struct cairn_sim *cluster, unsigned variant)
{
    uint32_t members = 7;
    uint64_t length = 0;

    for (unsigned i = 0; i < 2; i++) {
        members &= ~(1u << cairn_sim_wait_for_leader(cluster));
        ask_until_done(cluster, members, ++length);
    }
    for (unsigned server = 0; server < 3; server++) {
        if (((members >> server) & 1) == 0) {
            members |= 1u << server;
            ask_until_done(cluster, members, ++length);
        }
    }
    cairn_sim_recover(cluster);
}

/* Half of four servers decided nothing before, and a new member counts. */
static void new_member_raises_the_majority(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader;

    cairn_sim_append(cluster);
    ask_until_done(cluster, 0xf, 2);
    leader = cairn_sim_wait_for_leader(cluster);
    cairn_sim_disconnect(cluster, (leader + 1) % 4);
    cairn_sim_disconnect(cluster, (leader + 2) % 4);
    cairn_sim_expect_no_append(cluster, leader, 200);
    cairn_sim_recover(cluster);
}

/* The leader of two servers is asked to go, and the news does not get out. Only
 * the leader has the longer log, so only it can win the next election, although
 * its own log says that it is no member. */
static void leaving_server_is_still_needed(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned other = 1 - leader;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, other);
    ask_for(cluster, leader, 1u << other);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_connect(cluster, other);
    cairn_sim_recover(cluster);
}

/* Servers a, b, c and d are members. The leader a adds e, but only e hears of it.
 * Then b leads and removes a, and only c hears of that: two of three is a
 * majority. But a, d and e are three of five. If b does not first finish an
 * entry of its own term, which takes three of four, both majorities decide. */
static void two_changes_do_not_pass_each_other(struct cairn_sim *cluster, unsigned variant)
{
    unsigned a = cairn_sim_wait_for_leader(cluster);
    unsigned e = 4;
    unsigned b;
    unsigned c;
    unsigned d;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    for (unsigned server = 0; server < 4; server++) {
        if (server != a) {
            cairn_sim_disconnect(cluster, server);
        }
    }
    ask_for(cluster, a, 0x1f);
    cairn_sim_run_for(cluster, 35);
    cairn_sim_power_off(cluster, a);
    cairn_sim_power_off(cluster, e);
    cairn_sim_run_for(cluster, 10);
    for (unsigned server = 0; server < 4; server++) {
        cairn_sim_connect(cluster, server);
    }

    b = cairn_sim_wait_for_another_leader(cluster, a);
    c = (b + 1) % 4 == a ? (b + 2) % 4 : (b + 1) % 4;
    d = 6 - a - b - c;
    cairn_sim_disconnect(cluster, d); /* it voted, and hears nothing more */
    ask_for(cluster, b, 0xfu & ~(1u << a));
    cairn_sim_append_until_written(cluster, b);
    cairn_sim_run_for(cluster, 30);
    cairn_sim_power_off(cluster, b);
    cairn_sim_power_off(cluster, c);
    cairn_sim_run_for(cluster, 10);

    cairn_sim_connect(cluster, d);
    cairn_sim_power_on(cluster, a);
    cairn_sim_power_on(cluster, e);
    cairn_sim_run_for(cluster, 400);
    cairn_sim_recover(cluster);
}

/* A member set counts from the moment it is in the log. Server b holds two changes that
 * add d and e, but loses its power and forgets that they are decided. The leader a goes
 * on with d and e: three of five are enough. If b now counted only the changes that it
 * knows to be decided, b and c would be two of the first three and decide as well. */
static void members_count_before_they_are_decided(struct cairn_sim *cluster, unsigned variant)
{
    unsigned a = cairn_sim_wait_for_leader(cluster);
    unsigned b = (a + 1) % 3;
    unsigned c = (a + 2) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_power_off(cluster, c);
    ask_for(cluster, a, 0xf);
    cairn_sim_run_for(cluster, 30);
    ask_for(cluster, a, 0x1f);
    cairn_sim_run_for(cluster, variant);
    cairn_sim_power_off(cluster, b);
    cairn_sim_append(cluster);

    for (unsigned server = 0; server < 5; server++) {
        if (server != b && server != c) {
            cairn_sim_disconnect(cluster, server);
        }
    }
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_on(cluster, b);
    cairn_sim_power_on(cluster, c);
    cairn_sim_run_for(cluster, 400);
    cairn_sim_expect_no_append(cluster, b, 200);
    cairn_sim_recover(cluster);
}

static const struct test membership_tests[] = {
    {"follower_is_removed",
     {.servers = 3},
     .script = follower_is_removed,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE},

    {"server_joins_and_the_leader_goes",
     {.servers = 4, .members = 3},
     .script = server_joins_and_the_leader_goes,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE | CAIRN_SIM_SAW_LEADER_REMOVED},

    {"members_shrink_to_one_and_grow",
     {.servers = 3},
     .script = members_shrink_to_one_and_grow,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE | CAIRN_SIM_SAW_LEADER_REMOVED},

    {"new_member_raises_the_majority",
     {.servers = 4, .members = 3},
     .script = new_member_raises_the_majority,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE},

    {"leaving_server_is_still_needed",
     {.servers = 2},
     .script = leaving_server_is_still_needed,
     .variants = 1},

    {"two_changes_do_not_pass_each_other",
     {.servers = 5, .members = 4},
     .script = two_changes_do_not_pass_each_other,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    {"members_count_before_they_are_decided",
     {.servers = 5, .members = 3},
     .script = members_count_before_they_are_decided,
     .variants = 24,
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE},

    {"servers_join_and_leave_one_at_a_time",
     {.servers = 5,
      .members = 3,
      .faults = CAIRN_SIM_MEMBERSHIP | CAIRN_SIM_CUT | CAIRN_SIM_POWER_LOSS},
     .situation =
         CAIRN_SIM_SAW_MEMBERS_CHANGE | CAIRN_SIM_SAW_LEADER_REMOVED | CAIRN_SIM_SAW_NEW_LEADER},

    {"members_change_while_messages_are_late",
     {.servers = 5,
      .members = 3,
      .faults = CAIRN_SIM_MEMBERSHIP | CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_POWER_LOSS},
     .situation =
         CAIRN_SIM_SAW_MEMBERS_CHANGE | CAIRN_SIM_SAW_LATE_MESSAGE | CAIRN_SIM_SAW_NEW_LEADER},

    {"snapshot_keeps_the_members",
     {.servers = 5,
      .members = 3,
      .faults = CAIRN_SIM_MEMBERSHIP | CAIRN_SIM_CUT | CAIRN_SIM_POWER_LOSS | CAIRN_SIM_SNAPSHOT},
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"members_change_while_disks_fail",
     {.servers = 5,
      .members = 3,
      .faults = CAIRN_SIM_MEMBERSHIP | CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_SNAPSHOT |
                CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_MEMBERS_CHANGE | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},
};

const struct suite membership_suite = SUITE(membership);
