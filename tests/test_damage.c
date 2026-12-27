/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A server that cannot read an entry gets it from another one. It may drop the
 * entry only once nobody can have been told that it was decided. */

/* A server that cannot read an entry must find out whether it may have been
 * committed. These tests set up the cases that decide it, one by one. The
 * variant selects the write that gets damaged. */

/* Long enough for the servers that are left to do whatever they would do. */
enum { A_WHILE = 1000 };

/* A large odd step, so that nearby variants look at places far apart. */
static const uint64_t FAR = 2654435761;

static unsigned other_than(unsigned a, unsigned b)
{
    unsigned server = 0;

    while (server == a || server == b) {
        server++;
    }
    return server;
}

/* Damages an entry, or in every other run one of the writes that were marked: they may
 * also hold its name, a copy of it, or something else that came with it. */
static void damage(struct cairn_sim *cluster, unsigned server, unsigned entry, unsigned which)
{
    if (which % 2 == 0) {
        cairn_sim_damage_command(cluster, server, entry);
    } else {
        cairn_sim_damage_write(cluster, server, which / 2);
    }
}

/* A server says that its damage is repaired. To see whether it tells the truth,
 * it loses power at that moment, and the only other copy at hand gets damaged.
 * In every other run the entry is part of a snapshot by then. */
static void repaired_copy_is_a_real_one(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned first = (leader + variant) % 3;
    unsigned second = (leader + variant + 1) % 3;
    unsigned away = (leader + variant + 2) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_start_marking(cluster, first);
    cairn_sim_start_marking(cluster, second);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_stop_marking(cluster, first);
    cairn_sim_power_off(cluster, first);
    damage(cluster, first, 2, variant / 6);
    if (variant / 3 % 2 == 1) {
        if (first == leader) {
            cairn_sim_wait_for_another_leader(cluster, first);
        }
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, 100);
    }
    cairn_sim_power_on(cluster, first);
    for (unsigned i = 0; i < A_WHILE && !cairn_sim_saw(cluster, CAIRN_SIM_SAW_REPAIR); i++) {
        cairn_sim_run_for(cluster, 1);
    }
    cairn_sim_expect(cluster, cairn_sim_saw(cluster, CAIRN_SIM_SAW_REPAIR),
                     "a damaged server was not repaired");

    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
    }
    if (variant / 3 % 2 == 0) {
        damage(cluster, second, 2, variant / 6);
    } else if (cairn_sim_saw(cluster, CAIRN_SIM_SAW_SNAPSHOT_SENT)) {
        /* Otherwise the first server could mend itself and is still behind. Then the second one
         * has the only copy at hand of what came after. */
        cairn_sim_damage_snapshot(cluster, second);
    }
    cairn_sim_power_on(cluster, first);
    cairn_sim_power_on(cluster, second);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_power_on(cluster, away);
    cairn_sim_recover(cluster);
}

/* One server holds the only good copy and is away. Of the other two, one has a
 * bad copy and one never got the entry. Together they are a majority, but the
 * entry was answered, so they must wait. */
static void only_good_copy_is_away(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned follower = other_than(leader, leader);
    unsigned missed_it = other_than(leader, follower);
    unsigned bad = variant % 2 == 0 ? leader : follower;
    unsigned good = variant % 2 == 0 ? follower : leader;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_start_marking(cluster, bad);
    cairn_sim_disconnect(cluster, missed_it);
    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, bad);
    cairn_sim_disconnect(cluster, good);
    damage(cluster, bad, 2, variant / 2);
    cairn_sim_connect(cluster, missed_it);
    cairn_sim_power_on(cluster, bad);
    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_recover(cluster);
}

/* Three of five servers have the entry and two of them cannot read it. The
 * third is away. Four servers say that they cannot supply it, which is still
 * not enough to drop it. */
static void two_copies_are_bad(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned holders[3] = {leader, (leader + 1) % 5, (leader + 2) % 5};
    unsigned away = holders[variant % 3];

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_start_marking(cluster, holders[i]);
    }
    cairn_sim_disconnect(cluster, (leader + 3) % 5);
    cairn_sim_disconnect(cluster, (leader + 4) % 5);
    cairn_sim_append(cluster);
    if (variant / 3 % 2 == 1) {
        cairn_sim_run_for(cluster, 100); /* now all three can prove that it was decided */
    }
    cairn_sim_disconnect(cluster, away);
    for (unsigned i = 0; i < 3; i++) {
        if (holders[i] != away) {
            cairn_sim_power_off(cluster, holders[i]);
            damage(cluster, holders[i], 2, variant / 6);
            cairn_sim_power_on(cluster, holders[i]);
        }
    }
    cairn_sim_connect(cluster, (leader + 3) % 5);
    cairn_sim_connect(cluster, (leader + 4) % 5);
    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_recover(cluster);
}

/* Two servers each have an entry that no other server got, and cannot read it.
 * Neither of them may lead, and the third server has an older log, so nobody
 * wins an election until the entries are given up. */
static void unanswered_entries_are_given_up(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster);
    unsigned second;
    unsigned third;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, (first + 1) % 3);
    cairn_sim_disconnect(cluster, (first + 2) % 3);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_start_marking(cluster, first);
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_off(cluster, first);
    damage(cluster, first, 2, variant % 6);
    cairn_sim_connect(cluster, (first + 1) % 3);
    cairn_sim_connect(cluster, (first + 2) % 3);

    second = cairn_sim_wait_for_another_leader(cluster, first);
    third = 3 - first - second;
    cairn_sim_disconnect(cluster, third); /* before it hears from the new leader */
    cairn_sim_start_marking(cluster, second);
    cairn_sim_append_until_written(cluster, second);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_off(cluster, second);
    damage(cluster, second, 3, variant / 6);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_connect(cluster, third);
    cairn_sim_power_on(cluster, first);
    cairn_sim_power_on(cluster, second);
    cairn_sim_recover(cluster);
}

/* The bad server has acknowledged an entry to the leader b, and cannot read it
 * any more. The other three do not have it yet. If their word is enough to drop
 * it, b can still give it to one of them and count the bad server too. Then
 * three of five seem to have it, and only two do. Their word counts only once
 * they can no longer take anything from b. */
static void dropped_copy_is_not_counted(struct cairn_sim *cluster, unsigned variant)
{
    unsigned bad = cairn_sim_wait_for_leader(cluster);
    unsigned b = (bad + 1) % 5;
    unsigned others[3] = {(bad + 2) % 5, (bad + 3) % 5, (bad + 4) % 5};

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_disconnect(cluster, others[i]);
    }
    cairn_sim_start_marking(cluster, bad);
    cairn_sim_append_until_written(cluster, bad);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_stop_marking(cluster, bad);
    cairn_sim_power_off(cluster, bad);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_stop_clock(cluster, others[i]); /* so that only b stands */
    }
    cairn_sim_run_for(cluster, 10);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_connect(cluster, others[i]);
    }

    cairn_sim_expect(cluster, cairn_sim_wait_for_another_leader(cluster, bad) == b,
                     "a server that stands still was elected");
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_hold(cluster, b, others[i]);
    }
    cairn_sim_power_on(cluster, bad);
    cairn_sim_run_for(cluster, 30); /* it acknowledges the first entry of b */
    cairn_sim_stop_clock(cluster, b);
    cairn_sim_power_off(cluster, bad);
    damage(cluster, bad, 2, variant);
    cairn_sim_hold(cluster, bad, b);
    cairn_sim_power_on(cluster, bad);
    for (unsigned i = 0; i < 80 && !cairn_sim_saw(cluster, CAIRN_SIM_SAW_REPAIR); i++) {
        cairn_sim_run_for(cluster, 1);
    }

    cairn_sim_release(cluster);
    cairn_sim_hold(cluster, b, others[1]); /* what b sent reaches one server only */
    cairn_sim_hold(cluster, b, others[2]);
    cairn_sim_run_for(cluster, 60);
    cairn_sim_power_off(cluster, b);
    cairn_sim_power_off(cluster, others[0]);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_start_clock(cluster, others[i]);
    }
    cairn_sim_run_for(cluster, 200);
    cairn_sim_append_until_written(cluster, bad);
    cairn_sim_run_for(cluster, 400);
    cairn_sim_recover(cluster);
}

/* Two servers each lack an entry that the other one has, and the third never got
 * either. None of them can lead: two are damaged, and one has an older log. They
 * have to help each other without a leader. */
static void servers_help_without_a_leader(struct cairn_sim *cluster, unsigned variant)
{
    unsigned a = cairn_sim_wait_for_leader(cluster);
    unsigned b = (a + 1) % 3;
    unsigned behind = (a + 2) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, behind);
    cairn_sim_start_marking(cluster, a);
    cairn_sim_append_until_written(cluster, a);
    cairn_sim_run_for(cluster, 5 + variant % 4); /* its sync is over */
    cairn_sim_stop_marking(cluster, a);
    cairn_sim_start_marking(cluster, b);
    cairn_sim_append_until_written(cluster, a);
    cairn_sim_run_for(cluster, 25);
    cairn_sim_power_off(cluster, a);
    cairn_sim_power_off(cluster, b);
    damage(cluster, a, 2, variant / 4 % 6);
    damage(cluster, b, 3, variant / 24);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_connect(cluster, behind);
    cairn_sim_power_on(cluster, a);
    cairn_sim_power_on(cluster, b);
    cairn_sim_recover(cluster);
}

/* One of two copies has a wrong bit somewhere, and the other copy is away. */
static void every_bit_is_protected(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned bad = (leader + 1) % 3;
    unsigned behind = (leader + 2) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, behind);
    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    if (variant % 2 == 1) {
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, 50);
    }
    cairn_sim_power_off(cluster, bad);
    cairn_sim_flip_bit(cluster, bad, FAR * variant);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_connect(cluster, behind);
    cairn_sim_power_on(cluster, bad);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_append_until_written(cluster, bad);
    cairn_sim_append_until_written(cluster, behind);
    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_recover(cluster);
}

/* All three disks are damaged at once, each in another entry, so that every
 * entry has two good copies. */
static void each_server_misses_another_entry(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_wait_for_leader(cluster);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_append(cluster);
        cairn_sim_run_for(cluster, 100);
        cairn_sim_start_marking(cluster, server);
        cairn_sim_append(cluster);
        cairn_sim_run_for(cluster, 100);
        cairn_sim_stop_marking(cluster, server);
    }
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
        damage(cluster, server, 2 * server + 2, variant);
    }
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_on(cluster, server);
    }
    cairn_sim_recover(cluster);
}

/* Four entries on three servers, and any of these twelve copies may be bad. If each entry
 * has a good copy left, all come back. If one has none, nobody can know what it said, so
 * nothing may be answered any more, and nothing may be thrown away: here the copies turn
 * out to be readable after all, and then everything is still there. */
static void any_copy_may_be_bad(struct cairn_sim *cluster, unsigned variant)
{
    unsigned bad = (unsigned)(variant * FAR) % 4096;
    bool lost = false;

    cairn_sim_wait_for_leader(cluster);
    for (unsigned i = 0; i < 4; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 100);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
    }
    for (unsigned copy = 0; copy < 12; copy++) {
        if ((bad >> copy & 1) != 0) {
            cairn_sim_damage_command(cluster, copy % 3, copy / 3 + 1);
        }
        lost |= copy % 3 == 0 && (bad >> copy & 7) == 7;
    }
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_on(cluster, server);
    }
    if (!lost) {
        cairn_sim_expect_length(cluster, 4);
        cairn_sim_recover(cluster);
        return;
    }

    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_expect_no_append(cluster, 0, A_WHILE);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
    }
    for (unsigned copy = 0; copy < 12; copy++) {
        if ((bad >> copy / 3 * 3 & 7) == 7) {
            cairn_sim_mend_command(cluster, copy % 3, copy / 3 + 1);
        }
    }
    cairn_sim_recover(cluster);
}

/* A server that is behind sends an old snapshot. It arrives late, when the receiver has a newer
 * one that it cannot read. An old one would do as a repair, but then the receiver would forget
 * entries that were answered, and would vote for the server that never had them. */
static void old_snapshot_is_no_repair(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned bad = (leader + 1 + variant % 2) % 3;
    unsigned behind = 3 - leader - bad;

    for (unsigned i = 0; i < 4; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 100);
    cairn_sim_power_off(cluster, bad);
    cairn_sim_damage_command(cluster, bad, 2);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_hold(cluster, behind, bad);
    cairn_sim_disconnect(cluster, leader);
    cairn_sim_power_on(cluster, bad);
    cairn_sim_run_for(cluster, 40); /* it asks the server that will be behind */
    cairn_sim_connect(cluster, leader);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_disconnect(cluster, behind);
    for (unsigned i = 0; i < 60 + variant / 2; i++) {
        cairn_sim_append(cluster); /* until the snapshot is all that it has of the first ones */
    }
    cairn_sim_run_for(cluster, 100);

    cairn_sim_power_off(cluster, bad);
    cairn_sim_damage_snapshot(cluster, bad);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_on(cluster, bad);
    cairn_sim_run_for(cluster, 2);
    cairn_sim_connect(cluster, behind);
    cairn_sim_release(cluster);
    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_recover(cluster);
}

/* A server that was behind gets a snapshot, acknowledges it, and helps to decide what follows.
 * Then the snapshot turns out to be bad. It may look unfinished, but giving it up would give up
 * the entries after it, or all that the server has. The third server never saw them, and the two
 * would be a majority. How full the storage is by then decides what else is written with it. */
static void acknowledged_snapshot_is_not_given_up(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned late = (leader + 1 + variant % 2) % 3;
    unsigned third = 3 - leader - late;

    for (unsigned i = 0; i < variant / 2 % 40; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, late);
    for (unsigned i = 0; i < 40; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 50);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, third);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_connect(cluster, late);
    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, late);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_damage_snapshot(cluster, late);
    cairn_sim_connect(cluster, third);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_on(cluster, late);
    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_recover(cluster);
}

/* Two servers have the entry, and both copies are bad. One of them lost power as soon as the
 * entry was answered, so it cannot tell a bad copy from an unfinished write. The other one
 * knows that the entry was decided, and its word alone has to stop everybody. */
static void decided_entry_is_never_dropped(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned follower = (leader + 1 + variant % 2) % 3;
    unsigned without = 3 - leader - follower;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 100);
    cairn_sim_disconnect(cluster, without);
    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, follower);
    cairn_sim_run_for(cluster, 30);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_damage_command(cluster, leader, 2);
    cairn_sim_damage_command(cluster, follower, 2);
    cairn_sim_run_for(cluster, 10); /* nothing is under way any more */
    cairn_sim_connect(cluster, without);
    cairn_sim_power_on(cluster, leader);
    cairn_sim_power_on(cluster, follower);
    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_expect_no_append(cluster, without, A_WHILE);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_power_off(cluster, follower);
    cairn_sim_mend_command(cluster, leader, 2);
    cairn_sim_mend_command(cluster, follower, 2);
    cairn_sim_recover(cluster);
}

/* The same for a snapshot. It stands for entries that were decided, so it is never given up. */
static void any_snapshot_may_be_bad(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_wait_for_leader(cluster);
    for (unsigned i = 0; i < 4; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 100);
    cairn_sim_compact(cluster);
    cairn_sim_run_for(cluster, 100);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
        if ((variant >> server & 1) != 0) {
            cairn_sim_damage_snapshot(cluster, server);
        }
    }
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_on(cluster, server);
    }
    if (variant < 7) {
        cairn_sim_expect_length(cluster, 4);
        cairn_sim_recover(cluster);
        return;
    }

    cairn_sim_run_for(cluster, A_WHILE);
    cairn_sim_expect_no_append(cluster, 0, A_WHILE);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_power_off(cluster, server);
        cairn_sim_mend_snapshot(cluster, server);
    }
    cairn_sim_recover(cluster);
}

/* One server alone confirms a command, and right after that its only copy goes bad. It cannot
 * tell this from a write that a power cut interrupted, unless it made sure before it answered. */
static void only_copy_is_not_given_up(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    if (cairn_sim_servers(cluster) == 2) {
        cairn_sim_change_members(cluster, 1u << leader);
        cairn_sim_power_off(cluster, 1 - leader);
    }
    cairn_sim_append(cluster);
    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_damage_command(cluster, leader, 2);
    cairn_sim_power_on(cluster, leader);
    cairn_sim_run_for(cluster, 500);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_mend_command(cluster, leader, 2);
    cairn_sim_power_on(cluster, leader);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* A server that is no member any more lost its disk long ago. That says nothing about how many
 * of the present members' disks are bad. */
static void old_loss_excuses_nobody(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned gone = (leader + 1 + variant) % 4;
    unsigned behind = (gone + 1) % 4 == leader ? (gone + 2) % 4 : (gone + 1) % 4;
    unsigned server = 6 - leader - gone - behind;

    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, gone);
    cairn_sim_replace_disk(cluster, gone);
    cairn_sim_change_members(cluster, 0xfu & ~(1u << gone));
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, behind);
    cairn_sim_append(cluster);
    cairn_sim_power_off(cluster, server);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_damage_command(cluster, server, 2);
    cairn_sim_run_for(cluster, 10); /* until no message is on its way */
    cairn_sim_connect(cluster, behind);
    cairn_sim_power_on(cluster, gone);
    cairn_sim_power_on(cluster, server);
    cairn_sim_expect_no_append(cluster, behind, 1000);
    cairn_sim_recover(cluster);
}

/* The power fails on all servers right after they wrote a command, and none of the copies can
 * be read. Nobody may lead with such a log, and nobody can help. Still they must go on. */
static void no_copy_is_readable(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    bool has[3] = {false, false, false};

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    for (unsigned server = 0; server < 3; server++) {
        if (server != leader) {
            cairn_sim_cut(cluster, server, leader); /* so that it is not committed */
        }
    }
    cairn_sim_append_until_written(cluster, leader);
    for (unsigned i = 0; i < 30 && !(has[0] && has[1] && has[2]); i++) {
        for (unsigned server = 0; server < 3; server++) {
            if (!has[server] && cairn_sim_has_command(cluster, server, 2)) {
                has[server] = true;
                cairn_sim_power_off(cluster, server);
            }
        }
        cairn_sim_run_for(cluster, 1);
    }
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_damage_command(cluster, server, 2);
    }
    cairn_sim_recover(cluster);
}

/* Two servers have the second command: one by itself, and one in a snapshot that goes bad. That
 * one must not say that it never had it, or the third server decides without it. */
static void bad_snapshot_does_not_deny_an_entry(struct cairn_sim *cluster, unsigned variant)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);
    unsigned server = (leader + 1) % 3, behind = (leader + 2) % 3;

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, behind);
    cairn_sim_append(cluster);
    cairn_sim_compact(cluster);
    for (unsigned i = 0; i < A_WHILE && cairn_sim_agreed(cluster, leader) < 2; i++) {
        cairn_sim_run_for(cluster, 1);
    }
    cairn_sim_run_for(cluster, variant); /* the other one does not know yet that it may use it */
    cairn_sim_power_off(cluster, server);
    cairn_sim_run_for(cluster, 20);
    cairn_sim_power_off(cluster, leader);
    cairn_sim_damage_command(cluster, server, 2);
    cairn_sim_damage_snapshot(cluster, leader);
    cairn_sim_connect(cluster, behind);
    cairn_sim_power_on(cluster, server);
    cairn_sim_power_on(cluster, leader);
    cairn_sim_run_for(cluster, 1000);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_power_off(cluster, i);
    }
    cairn_sim_mend_command(cluster, server, 2);
    cairn_sim_mend_snapshot(cluster, leader);
    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_power_on(cluster, i);
    }
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* The first of two members adds a third one, and the two decide the fourth command. Then the
 * first one loses the news, and with a bad fifth command also the change of members. When the
 * fourth goes bad too, nobody at hand knows that a third server has it. */
static void change_of_members_is_not_forgotten(struct cairn_sim *cluster, unsigned variant)
{
    unsigned first = cairn_sim_wait_for_leader(cluster);
    unsigned second = 1 - first, third = 2;

    for (unsigned i = 0; i < 3; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_run_for(cluster, 50);
    cairn_sim_disconnect(cluster, second);
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_append_until_written(cluster, first);
    cairn_sim_ask_for_members(cluster, first, 7);
    cairn_sim_run_for(cluster, 12);
    cairn_sim_ask_for_members(cluster, first, 7);
    cairn_sim_run_for(cluster, 4 + variant % 12); /* one message holds four commands */
    cairn_sim_disconnect(cluster, third);
    cairn_sim_run_for(cluster, 12);
    cairn_sim_power_off(cluster, first);
    cairn_sim_damage_command(cluster, first, 5);
    cairn_sim_connect(cluster, second);
    cairn_sim_connect(cluster, third);
    cairn_sim_power_on(cluster, first);
    for (unsigned i = 0; i < 400 && !cairn_sim_leads(cluster, first); i++) {
        cairn_sim_run_for(cluster, 1);
    }
    cairn_sim_disconnect(cluster, second);
    cairn_sim_disconnect(cluster, third);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_power_off(cluster, first);
    cairn_sim_damage_command(cluster, first, 4);
    cairn_sim_power_on(cluster, first);
    cairn_sim_connect(cluster, second);
    cairn_sim_run_for(cluster, 1000);
    cairn_sim_recover(cluster);
}

static const struct test damage_tests[] = {
    {"only_copy_is_not_given_up",
     {.servers = 1, .command_size = 40},
     .script = only_copy_is_not_given_up,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_DAMAGE},

    {"only_copy_is_not_given_up_after_a_change",
     {.servers = 2, .command_size = 40},
     .script = only_copy_is_not_given_up,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_MEMBERS_CHANGE},

    {"old_loss_excuses_nobody",
     {.servers = 4, .command_size = 40},
     .script = old_loss_excuses_nobody,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_LOST_DISK},

    {"no_copy_is_readable",
     {.servers = 3, .command_size = 40},
     .script = no_copy_is_readable,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_ALL_DOWN},

    {"bad_snapshot_does_not_deny_an_entry",
     {.servers = 3, .command_size = 40},
     .script = bad_snapshot_does_not_deny_an_entry,
     .variants = 3,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_TWO_DAMAGED},

    {"change_of_members_is_not_forgotten",
     {.servers = 3, .members = 2, .command_size = 256},
     .script = change_of_members_is_not_forgotten,
     .variants = 12,
     .situation = CAIRN_SIM_SAW_DAMAGE},

    {"any_snapshot_may_be_bad",
     {.servers = 3, .command_size = 40},
     .script = any_snapshot_may_be_bad,
     .variants = 8,
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"acknowledged_snapshot_is_not_given_up",
     {.servers = 3, .faults = CAIRN_SIM_SMALL_DISK, .command_size = 100},
     .script = acknowledged_snapshot_is_not_given_up,
     .variants = 80,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_SNAPSHOT_SENT | CAIRN_SIM_SAW_REPAIR},

    {"old_snapshot_is_no_repair",
     {.servers = 3, .faults = CAIRN_SIM_SMALL_DISK, .command_size = 100},
     .script = old_snapshot_is_no_repair,
     .variants = 160,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"decided_entry_is_never_dropped",
     {.servers = 3, .command_size = 40},
     .script = decided_entry_is_never_dropped,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED},

    {"any_copy_may_be_bad",
     {.servers = 3, .command_size = 40},
     .script = any_copy_may_be_bad,
     .variants = 4096,
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR},

    {"repaired_copy_is_a_real_one",
     {.servers = 3, .command_size = 40},
     .script = repaired_copy_is_a_real_one,
     .variants = 72,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"only_good_copy_is_away",
     {.servers = 3, .command_size = 40},
     .script = only_good_copy_is_away,
     .variants = 32,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"two_copies_are_bad",
     {.servers = 5, .command_size = 40},
     .script = two_copies_are_bad,
     .variants = 96,
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR},

    {"unanswered_entries_are_given_up",
     {.servers = 3, .command_size = 40},
     .script = unanswered_entries_are_given_up,
     .variants = 72,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"dropped_copy_is_not_counted",
     {.servers = 5, .command_size = 40},
     .script = dropped_copy_is_not_counted,
     .variants = 24,
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_NEW_LEADER},

    {"servers_help_without_a_leader",
     {.servers = 3, .command_size = 40},
     .script = servers_help_without_a_leader,
     .variants = 144,
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR},

    {"every_bit_is_protected",
     {.servers = 3},
     .script = every_bit_is_protected,
     .variants = 1 << 20,
     .situation = CAIRN_SIM_SAW_DAMAGE},

    {"each_server_misses_another_entry",
     {.servers = 3, .command_size = 40},
     .script = each_server_misses_another_entry,
     .variants = 16,
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR},

    /* A damaged entry may be decided, so it must not be cut off. */
    {"damaged_entry_is_restored",
     {.servers = 3, .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"damaged_server_comes_back",
     {.servers = 3, .faults = CAIRN_SIM_KILL | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    {"damaged_server_does_not_lead",
     {.servers = 3,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_LATE_MESSAGE},

    /* Nobody else can say how a server voted. */
    {"term_and_vote_survive_damage",
     {.servers = 3,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_CLOCK_JUMP | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_NEW_LEADER},

    {"snapshot_survives_damage",
     {.servers = 3,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_SNAPSHOT_READ | CAIRN_SIM_SAW_REPAIR},

    {"damage_is_told_from_a_torn_write",
     {.servers = 3,
      .faults = CAIRN_SIM_POWER_LOSS | CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_SLOW_DISK |
                CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_REPAIR},

    {"damaged_command_is_not_applied",
     {.servers = 5,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_POWER_LOSS | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},

    /* A server that lost the command of an entry has no copy to count. */
    {"unreadable_entry_is_not_acknowledged",
     {.servers = 5,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_BLACKOUT | CAIRN_SIM_POWER_LOSS | CAIRN_SIM_CUT |
                CAIRN_SIM_SLOW_DISK | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_TORN_WRITE | CAIRN_SIM_SAW_ALL_DOWN},

    /* Two disks of five may lose the same entry. */
    {"two_disks_fail_together",
     {.servers = 5,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_BLACKOUT | CAIRN_SIM_CUT | CAIRN_SIM_SLOW_DISK |
                CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_TWO_DAMAGED | CAIRN_SIM_SAW_REPAIR},

    /* An old snapshot must not replace a newer one, even if that is damaged. */
    {"repair_does_not_go_back",
     {.servers = 3,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_DELAY | CAIRN_SIM_SNAPSHOT |
                CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_SNAPSHOT_SENT | CAIRN_SIM_SAW_LATE_MESSAGE},

    {"entry_is_not_dropped_on_one_answer",
     {.servers = 3,
      .faults = CAIRN_SIM_KILL | CAIRN_SIM_CUT | CAIRN_SIM_PAUSE | CAIRN_SIM_DISK_DAMAGE},
     .situation = CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_REPAIR},
};

const struct suite damage_suite = SUITE(damage);
