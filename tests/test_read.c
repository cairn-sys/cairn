/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* A read sees every append that was answered before the read began. */

/* The first leader misses the election and the second write. Resume its
 * clock only after the client has heard back from the new majority. */
static void replaced_leader_does_not_answer(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_disconnect(cluster, old);
    cairn_sim_stop_clock(cluster, old);
    cairn_sim_append(cluster);
    cairn_sim_hold(cluster, old, (old + 1) % 3);
    cairn_sim_hold(cluster, old, (old + 2) % 3);
    cairn_sim_connect(cluster, old);
    cairn_sim_start_clock(cluster, old);
    cairn_sim_read_from(cluster, old);
    cairn_sim_release(cluster);
    cairn_sim_recover(cluster);
}

/* A leader was replaced and does not know. It gets a read, and then answers
 * that its followers gave before the new leader was elected. */
static void old_answers_do_not_confirm_a_read(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);

    cairn_sim_append(cluster);
    cairn_sim_run_for(cluster, 20 + variant); /* some answers are always under way */
    cairn_sim_stop_clock(cluster, old);
    cairn_sim_hold(cluster, old, (old + 1) % 3);
    cairn_sim_hold(cluster, old, (old + 2) % 3);
    cairn_sim_wait_for_another_leader(cluster, old);
    cairn_sim_append(cluster);
    cairn_sim_read_from(cluster, old);
    cairn_sim_release(cluster);
    cairn_sim_run_for(cluster, 20);
    cairn_sim_start_clock(cluster, old);
    cairn_sim_recover(cluster);
}

/* A new leader has every entry that was decided, but it may not know yet that
 * it was. The last append is answered, and nobody else hears so. One follower
 * is far behind, so the new leader is confirmed long before it can catch up. */
static void new_leader_does_not_answer_too_early(struct cairn_sim *cluster, unsigned variant)
{
    unsigned old = cairn_sim_wait_for_leader(cluster);
    unsigned next = (old + 1) % 3;
    unsigned behind = (old + 2) % 3;

    cairn_sim_disconnect(cluster, behind);
    for (unsigned i = 0; i < 12; i++) {
        cairn_sim_append(cluster);
    }
    cairn_sim_disconnect(cluster, next); /* the last news from the old leader is lost */
    cairn_sim_power_off(cluster, old);
    cairn_sim_run_for(cluster, 10);
    cairn_sim_connect(cluster, next);
    cairn_sim_connect(cluster, behind);
    cairn_sim_expect(cluster, cairn_sim_wait_for_another_leader(cluster, old) == next,
                     "a server that lacks decided entries leads");
    cairn_sim_read_from(cluster, next);
    cairn_sim_recover(cluster);
}

static const struct test read_tests[] = {
    {"replaced_leader_does_not_answer",
     {.servers = 3},
     .script = replaced_leader_does_not_answer,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_TWO_LEADERS},

    {"old_answers_do_not_confirm_a_read",
     {.servers = 3},
     .script = old_answers_do_not_confirm_a_read,
     .variants = 8,
     .situation = CAIRN_SIM_SAW_TWO_LEADERS},

    {"new_leader_does_not_answer_too_early",
     {.servers = 3},
     .script = new_leader_does_not_answer_too_early,
     .variants = 1,
     .situation = CAIRN_SIM_SAW_NEW_LEADER},

    /* A leader that was replaced without knowing it must not serve reads. */
    {"read_sees_every_answered_append",
     {.servers = 3, .faults = CAIRN_SIM_CUT | CAIRN_SIM_PAUSE},
     .situation = CAIRN_SIM_SAW_TWO_LEADERS},

    /* Nor may it trust its clock to tell. */
    {"read_does_not_rely_on_clocks",
     {.servers = 3, .faults = CAIRN_SIM_CLOCK_JUMP | CAIRN_SIM_CUT | CAIRN_SIM_PAUSE},
     .situation = CAIRN_SIM_SAW_TWO_LEADERS},
};

const struct suite read_suite = SUITE(read);
