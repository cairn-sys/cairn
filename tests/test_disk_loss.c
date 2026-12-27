/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A server with an empty disk has forgotten its votes and its copies. The
 * others must stop counting them before it may take part again. */

/* The disk of one server is gone, and then another server fails. */
static void new_disk_gets_everything(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned server = (leader + variant) % 3;

    cairn_sim_append(cluster);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_power_off(cluster, server);
    cairn_sim_replace_disk(cluster, server);
    cairn_sim_power_on(cluster, server);
    cairn_sim_run_for(cluster, 1000);
    cairn_sim_expect(cluster, cairn_sim_saw(cluster, CAIRN_SIM_SAW_REPAIR),
                     "a server with a new disk did not come back");
    cairn_sim_power_off(cluster, (server + 1) % 3);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* The old leader is alone and does not know that it was replaced. A server that
 * voted against it comes back with an empty disk. If that server took part
 * before a majority knows of its new disk, the two would undo what the others
 * decided. */
static void new_disk_does_not_help_an_old_leader(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);
    unsigned other = (old + 1 + variant) % 3;
    unsigned empty = 3 - old - other;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_stop_clock(cluster, old);
    cairn_sim_disconnect(cluster, old);
    cairn_sim_wait_for_another_leader(cluster, old);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_power_off(cluster, other);
    cairn_sim_power_off(cluster, empty);
    cairn_sim_replace_disk(cluster, empty);
    cairn_sim_connect(cluster, old);
    cairn_sim_start_clock(cluster, old);
    cairn_sim_power_on(cluster, empty);
    cairn_sim_append_until_written(cluster, old);
    cairn_sim_run_for(cluster, 1000);
    cairn_sim_recover(cluster);
}

/* The same with a read. A server that has forgotten the newer leader must not confirm to the
 * old one that it still leads. */
static void new_disk_does_not_confirm_an_old_leader(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);
    unsigned other = (old + 1 + variant) % 3;
    unsigned empty = 3 - old - other;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_stop_clock(cluster, old);
    cairn_sim_disconnect(cluster, old);
    cairn_sim_wait_for_another_leader(cluster, old);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_power_off(cluster, other);
    cairn_sim_power_off(cluster, empty);
    cairn_sim_replace_disk(cluster, empty);
    cairn_sim_connect(cluster, old);
    cairn_sim_power_on(cluster, empty);
    cairn_sim_run_for(cluster, 20);
    cairn_sim_read_from(cluster, old);
    cairn_sim_run_for(cluster, 5);
    cairn_sim_start_clock(cluster, old);
    cairn_sim_run_for(cluster, 300);
    cairn_sim_recover(cluster);
}

/* One server cannot read an entry that nobody else got. Another one has lost its
 * disk and does not vote. The third has an older log, so it cannot win either.
 * The entry has to go, or no server ever leads again. */
static void lost_disk_does_not_keep_an_entry(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster);
    unsigned empty = (first + 1 + variant % 2) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, (first + 1) % 3);
    cairn_sim_disconnect(cluster, (first + 2) % 3);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_start_marking(cluster, first);
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_run_for(cluster, 10);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
    }
    cairn_sim_damage_write(cluster, first, variant / 2);
    cairn_sim_replace_disk(cluster, empty);
    cairn_sim_recover(cluster);
}

/* A server loses its disk twice. After the second time it first meets an old leader that knows
 * nothing of the first time. If the server took the same number again, the record of the first
 * loss would let it take part before it has got back what it acknowledged in between. Two
 * servers have missed that, and three of five are enough to undo it. */
static void second_loss_is_told_from_the_first(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);
    unsigned twice = (old + 1) % 5;
    unsigned missed = (old + 2) % 5;
    unsigned leader;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_stop_clock(cluster, old); /* it does not notice that it is replaced */
    cairn_sim_disconnect(cluster, old);
    leader = cairn_sim_wait_for_another_leader(cluster, old);
    if (leader == twice || leader == missed) {
        cairn_sim_transfer(cluster, (old + 3) % 5);
        leader = (old + 3) % 5;
    }
    cairn_sim_power_off(cluster, twice);
    cairn_sim_replace_disk(cluster, twice);
    cairn_sim_power_on(cluster, twice);
    cairn_sim_run_for(cluster, 500);
    cairn_sim_disconnect(cluster, missed);
    for (unsigned i = 0; i < 30; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 50);

    cairn_sim_power_off(cluster, twice);
    cairn_sim_replace_disk(cluster, twice);
    cairn_sim_disconnect(cluster, leader);
    for (unsigned i = 2; i < 5; i++) {
        cairn_sim_cut(cluster, old, (old + i) % 5);
        cairn_sim_cut(cluster, (old + i) % 5, old);
    }
    cairn_sim_connect(cluster, old);
    cairn_sim_power_on(cluster, twice);
    cairn_sim_start_clock(cluster, old);
    cairn_sim_run_for(cluster, 16 + variant); /* both leaders lack a majority, and soon notice */
    cairn_sim_disconnect(cluster, old);
    cairn_sim_connect(cluster, leader);
    for (unsigned i = 0; i < 200 && cairn_sim_is_damaged(cluster, twice); i++) {
        cairn_sim_run_for(cluster, 1);
    }
    cairn_sim_power_off(cluster, leader);
    cairn_sim_power_off(cluster, leader == (old + 3) % 5 ? (old + 4) % 5 : (old + 3) % 5);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_connect(cluster, missed);
    cairn_sim_run_for(cluster, 1000);
    cairn_sim_recover(cluster);
}

static const struct test disk_loss_tests[] = {
    {"second_loss_is_told_from_the_first",
     {.servers = 5},
     .script = second_loss_is_told_from_the_first,
     .variants = 20,
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_REPAIR | CAIRN_SIM_SAW_NEW_LEADER},

    {"new_disk_gets_everything",
     {.servers = 3},
     .script = new_disk_gets_everything,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_REPAIR},

    {"new_disk_does_not_confirm_an_old_leader",
     {.servers = 3},
     .script = new_disk_does_not_confirm_an_old_leader,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_NEW_LEADER},

    {"new_disk_does_not_help_an_old_leader",
     {.servers = 3},
     .script = new_disk_does_not_help_an_old_leader,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_NEW_LEADER},

    {"lost_disk_does_not_keep_an_entry",
     {.servers = 3},
     .script = lost_disk_does_not_keep_an_entry,
     .variants = 6,
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_TWO_DAMAGED},

    {"server_with_a_new_disk_does_not_vote",
     {.servers = 3,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_DISK_LOSS},
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_LATE_MESSAGE},

    {"server_with_a_new_disk_comes_back",
     {.servers = 3, .faults = CAIRN_SIM_KILL | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_DISK_LOSS},
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_REPAIR | CAIRN_SIM_SAW_SNAPSHOT_SENT},

    {"two_disks_of_five_are_replaced",
     {.servers = 5,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_POWER_LOSS | CAIRN_SIM_DISK_LOSS},
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR},

    {"disks_are_replaced_or_damaged",
     {.servers = 5,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_BLACKOUT | CAIRN_SIM_SNAPSHOT |
                CAIRN_SIM_DISK_DAMAGE | CAIRN_SIM_DISK_LOSS},
     .situation = CAIRN_SIM_SAW_LOST_DISK | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_TWO_DAMAGED |
                  CAIRN_SIM_SAW_REPAIR},
};

const struct suite disk_loss_suite = SUITE(disk_loss);
