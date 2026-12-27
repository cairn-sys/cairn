/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* Storage has a fixed size and is written over and over. Nothing may be
 * overwritten while it is still needed. */

/* The longest damage begins anywhere on the disk of one server. The only other
 * copy of the last command is away. */
static void every_stretch_is_survived(struct cairn_sim *cluster, unsigned variant)
{
    static const uint64_t far = 2654435761; /* so that nearby variants look at places far apart */
    unsigned leader;
    unsigned bad;
    unsigned behind;

    for (unsigned i = 0; i < 40; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 100);
    leader = cairn_sim_wait_for_leader(cluster);
    bad = (leader + 1) % 3;
    behind = (leader + 2) % 3;
    cairn_sim_disconnect(cluster, behind);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_power_off(cluster, bad);
    cairn_sim_damage_stretch(cluster, bad, far * variant);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_connect(cluster, behind);
    cairn_sim_power_on(cluster, bad);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_append_until_written(cluster, bad);
    cairn_sim_append_until_written(cluster, behind);
    cairn_sim_run_for(cluster, 1000);
    cairn_sim_recover(cluster);
}

/* The power fails again and again while one server writes on. Whenever it moves to the other
 * half of its storage, or does something like it, what it needs has to be whole somewhere. */
static void move_is_safe_at_any_moment(struct cairn_sim *cluster, unsigned variant)
{
    for (unsigned length = 1; length <= 200; length++) {
        cairn_sim_append(cluster);
        cairn_sim_run_for(cluster, (variant + length) % 13);
        cairn_sim_restart(cluster);
    }
    cairn_sim_expect_length(cluster, 200);
    cairn_sim_recover(cluster);
}

/* A follower moves to the other half of its storage and gets a command at that moment. The move
 * takes two slow syncs. After the first one the command is on disk, but a power cut would still
 * bring the old half back, without it. */
static void command_waits_until_the_move_counts(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned server = (leader + 1 + variant % 2) % 3, away = 3 - leader - server;

    cairn_sim_append(cluster);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, away);
    cairn_sim_compact(cluster);
    for (unsigned i = 0; i < 400 && cairn_sim_agreed(cluster, leader) < 2; i++) {
        cairn_sim_run_for(cluster, 1);
    }
    cairn_sim_slow_down(cluster, server);
    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, server);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_connect(cluster, away);
    cairn_sim_power_on(cluster, server);
    cairn_sim_run_for(cluster, 3000);
    cairn_sim_recover(cluster);
}

static const struct test space_tests[] = {
    {"command_waits_until_the_move_counts",
     {.servers = 3},
     .script = command_waits_until_the_move_counts,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_TORN_WRITE},

    {"move_is_safe_at_any_moment",
     {.servers = 1, .faults = CAIRN_SIM_SMALL_DISK, .command_size = 100},
     .script = move_is_safe_at_any_moment,
     .variants = 13,
     .situation = CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_SPACE_REUSED},

    {"every_stretch_is_survived",
     {.servers = 3, .faults = CAIRN_SIM_SMALL_DISK},
     .script = every_stretch_is_survived,
     .variants = 1 << 20,
     .situation = CAIRN_SIM_SAW_DAMAGE},

    /* A server that restarts with a full log has to know what is decided before it can free
     * any space. */
    {"space_is_reused",
     {.servers = 3, .faults = CAIRN_SIM_SMALL_DISK | CAIRN_SIM_CUT | CAIRN_SIM_POWER_LOSS},
     .situation = CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_NEW_LEADER},

    /* Old records are still needed until the new ones are durable. */
    {"space_is_reused_only_after_a_sync",
     {.servers = 3,
      .faults = CAIRN_SIM_SMALL_DISK | CAIRN_SIM_BLACKOUT | CAIRN_SIM_KILL | CAIRN_SIM_SLOW_DISK},
     .situation =
         CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_UNSYNCED_RESTART},

    /* One stretch can reach from the end of one copy into the next copy. */
    {"damage_reaches_two_copies",
     {.servers = 3, .faults = CAIRN_SIM_SMALL_DISK | CAIRN_SIM_KILL | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    /* Then a record can lose its end in one copy and its start in the other. The server may
     * also have no space left when the repair arrives. */
    {"damage_ends_inside_a_record",
     {.servers = 3,
      .faults = CAIRN_SIM_SMALL_DISK | CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    /* A record that was unreadable once may be readable the next time. */
    {"damage_goes_away",
     {.servers = 3,
      .faults = CAIRN_SIM_SMALL_DISK | CAIRN_SIM_BLACKOUT | CAIRN_SIM_KILL | CAIRN_SIM_SNAPSHOT |
                CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_ALL_DOWN},

    {"damage_and_power_loss_with_little_space",
     {.servers = 3,
      .faults = CAIRN_SIM_SMALL_DISK | CAIRN_SIM_BLACKOUT | CAIRN_SIM_KILL | CAIRN_SIM_SNAPSHOT |
                CAIRN_SIM_POWER_LOSS | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_TORN_WRITE},
};

const struct suite space_suite = SUITE(space);
