/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* Servers that applied the same commands have the same state. If one does not, and
 * fewer than half are wrong, a majority with one state is right. */

/* Whoever is wrong, leader or not, stops and rebuilds its state. That takes no new
 * command: the state may go wrong while nothing happens. */
static void wrong_state_is_found(struct cairn_sim *cluster, unsigned variant)
{
    unsigned wrong = (cairn_sim_wait_for_leader(cluster) + variant) % cairn_sim_servers(cluster);

    cairn_sim_append(cluster);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, wrong, 0);
    cairn_sim_expect_right_states(cluster);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* The leader is wrong, and one server needs its snapshot. If it got a wrong one,
 * two of three would be wrong, and they would be the majority. */
static void wrong_state_is_not_passed_on(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned behind = (leader + 1 + variant) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, behind);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, leader, 0);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_connect(cluster, behind);
    cairn_sim_expect_right_states(cluster);
    cairn_sim_recover(cluster);
}

/* Two of five servers go wrong in the same way, as with a mistake in a program that
 * only they run. They agree with each other, but three do not agree with them. */
static void majority_is_right(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, (leader + variant) % 5, 0);
    cairn_sim_spoil_state(cluster, (leader + variant + 1) % 5, 0);
    cairn_sim_expect_right_states(cluster);
    cairn_sim_recover(cluster);
}

/* Two of four servers say one thing and two another. Nobody can tell who is right,
 * so no server may stop, and no entry may be replaced: the log is all that is left
 * to find out. Here the power fails, and the log makes them right again. */
static void half_is_not_enough(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, (leader + variant) % 4, 0);
    cairn_sim_spoil_state(cluster, (leader + variant + 1) % 4, 0);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_expect(cluster, !cairn_sim_saw(cluster, CAIRN_SIM_SAW_WRONG_STOPPED),
                     "a server was called wrong without a majority");
    cairn_sim_append(cluster);
    cairn_sim_restart(cluster);
    cairn_sim_recover(cluster);
}

/* Without a majority no space gets free. So the servers decline commands in time, and
 * still have room for what helps them: once their states agree, they go on. */
static void full_storage_waits_for_a_majority(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, (leader + variant) % 4, 0);
    cairn_sim_spoil_state(cluster, (leader + variant + 1) % 4, 0);
    cairn_sim_append_until_declined(cluster, leader, 200);
    cairn_sim_run_for(cluster, 500);
    cairn_sim_expect(cluster, !cairn_sim_saw(cluster, CAIRN_SIM_SAW_WRONG_STOPPED),
                     "a server was called wrong without a majority");
    cairn_sim_restart(cluster);
    cairn_sim_recover(cluster);
}

/* The same, but each new leader adds an entry of its own, until no server has room to
 * lead. Then they can still compare their snapshots, because that takes no leader. A
 * damaged server takes its repair although it is full. */
static void states_are_compared_without_a_leader(struct cairn_sim *cluster, unsigned variant)
{
    static const uint64_t far = 2654435761; /* so that nearby variants look at places far apart */
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, (leader + variant) % 4, 0);
    cairn_sim_spoil_state(cluster, (leader + variant + 1) % 4, 0);
    cairn_sim_append_until_declined(cluster, leader, 200);
    cairn_sim_run_for(cluster, 50);
    for (unsigned i = 0; i < 100; i++) {
        for (unsigned server = 0; server < 4; server++) {
            cairn_sim_disconnect(cluster, server);
        }
        cairn_sim_run_for(cluster, 60);
        for (unsigned server = 0; server < 4; server++) {
            cairn_sim_connect(cluster, server);
        }
        cairn_sim_run_for(cluster, 60);
    }
    for (unsigned server = 0; server < 4; server++) {
        cairn_sim_power_off(cluster, server);
    }
    cairn_sim_damage_stretch(cluster, variant / 4 % 4, far * variant);
    cairn_sim_recover(cluster);
}

/* A server takes a wrong snapshot and loses power before anybody has compared it. */
static void server_starts_from_an_agreed_snapshot(struct cairn_sim *cluster, unsigned variant)
{
    unsigned wrong = (cairn_sim_wait_for_leader(cluster) + variant % 3) % 3;

    cairn_sim_append(cluster);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, wrong, 0);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, variant);
    cairn_sim_power_off(cluster, wrong);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_on(cluster, wrong);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_expect_right_states(cluster);
    cairn_sim_recover(cluster);
}

/* Two of four servers say something wrong, restart, and are right from then on. The
 * leader has to believe what they say now, or it never has a majority. */
static void rebuilt_servers_count_again(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned wrong[2] = {(leader + 1 + variant) % 4, (leader + 1 + (variant + 1) % 3) % 4};

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_spoil_state(cluster, wrong[0], 0);
    cairn_sim_spoil_state(cluster, wrong[1], 0);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 100);
    for (unsigned i = 0; i < 4; i++) {
        cairn_sim_power_off(cluster, wrong[i % 2]);
        cairn_sim_run_for(cluster, 10);
        cairn_sim_power_on(cluster, wrong[i % 2]);
        cairn_sim_run_for(cluster, 100);
    }
    cairn_sim_expect(cluster, cairn_sim_saw(cluster, CAIRN_SIM_SAW_SNAPSHOT_READ),
                     "servers with the same state did not agree on a snapshot");
    cairn_sim_recover(cluster);
}

static const struct test state_tests[] = {
    {"wrong_state_is_found",
     {.servers = 3},
     .script = wrong_state_is_found,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_WRONG_STATE | CAIRN_SIM_SAW_WRONG_STOPPED},

    {"wrong_state_is_not_passed_on",
     {.servers = 3},
     .script = wrong_state_is_not_passed_on,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_WRONG_STATE},

    {"majority_is_right",
     {.servers = 5},
     .script = majority_is_right,
     .variants = 5,
     .situation = CAIRN_SIM_SAW_WRONG_STATE | CAIRN_SIM_SAW_WRONG_STOPPED},

    {"half_is_not_enough",
     {.servers = 4},
     .script = half_is_not_enough,
     .variants = 4,
     .situation = CAIRN_SIM_SAW_WRONG_STATE},

    {"full_storage_waits_for_a_majority",
     {.servers = 4, .faults = CAIRN_SIM_SMALL_DISK, .equal_commands = true, .command_size = 100},
     .script = full_storage_waits_for_a_majority,
     .variants = 4,
     .situation = CAIRN_SIM_SAW_WRONG_STATE},

    {"states_are_compared_without_a_leader",
     {.servers = 4, .faults = CAIRN_SIM_SMALL_DISK, .equal_commands = true, .command_size = 100},
     .script = states_are_compared_without_a_leader,
     .variants = 1 << 20,
     .situation = CAIRN_SIM_SAW_WRONG_STATE | CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_DAMAGE},

    {"server_starts_from_an_agreed_snapshot",
     {.servers = 3},
     .script = server_starts_from_an_agreed_snapshot,
     .variants = 40,
     .situation = CAIRN_SIM_SAW_WRONG_STATE | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"rebuilt_servers_count_again",
     {.servers = 4},
     .script = rebuilt_servers_count_again,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_WRONG_STATE | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"states_go_wrong_while_servers_restart",
     {.servers = 3,
      .faults = CAIRN_SIM_WRONG_STATE | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_POWER_LOSS | CAIRN_SIM_CUT},
     .situation = CAIRN_SIM_SAW_WRONG_STOPPED | CAIRN_SIM_SAW_SNAPSHOT_SENT |
                  CAIRN_SIM_SAW_SNAPSHOT_READ | CAIRN_SIM_SAW_NEW_LEADER},

    {"states_go_wrong_while_disks_fail",
     {.servers = 5,
      .faults = CAIRN_SIM_WRONG_STATE | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_KILL |
                CAIRN_SIM_DISK_DAMAGE | CAIRN_SIM_DELAY},
     .situation = CAIRN_SIM_SAW_WRONG_STOPPED | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"states_go_wrong_with_little_space",
     {.servers = 3, .faults = CAIRN_SIM_WRONG_STATE | CAIRN_SIM_SMALL_DISK | CAIRN_SIM_CUT},
     .situation = CAIRN_SIM_SAW_WRONG_STOPPED | CAIRN_SIM_SAW_SPACE_REUSED},
};

const struct suite state_suite = SUITE(state);
