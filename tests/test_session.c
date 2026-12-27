/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

#include "cairn/replica.h"

/* A client that hears nothing asks again. Its command still counts once, and
 * every answer names the same position. */

/* A client that asked the wrong server must not have to wait for a timeout. */
static void every_server_answers(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_wait_for_leader(cluster);
    for (unsigned server = 0; server < 3; server++) {
        cairn_sim_expect(cluster, cairn_sim_answers(cluster, server, variant == 1),
                         "a server left a request without an answer");
    }
    cairn_sim_recover(cluster);
}

/* The answer gets lost, and before the client asks again the cluster takes a
 * snapshot, restarts or does both. What was answered must not be forgotten. */
static void retry_gets_the_first_answer(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_append(cluster);
    cairn_sim_append_unheard(cluster);
    cairn_sim_run_for(cluster, 50);
    if ((variant & 1) != 0) {
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, 50);
    }
    if ((variant & 2) != 0) {
        cairn_sim_restart(cluster);
        cairn_sim_wait_for_leader(cluster);
    }
    cairn_sim_retry(cluster);
    cairn_sim_expect_length(cluster, 2);
    cairn_sim_recover(cluster);
}

/* One client has three requests open. The oldest gets no answer, the others do. Only what is
 * older than all of them may be forgotten. */
static void open_requests_do_not_hide_each_other(struct cairn_sim *cluster, unsigned variant)
{
    cairn_sim_append(cluster);
    cairn_sim_append_unheard(cluster);
    for (unsigned i = 2; i <= CAIRN_OPEN_REQUESTS; i++) {
        cairn_sim_append(cluster);
    }
    if ((variant & 1) != 0) {
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, 50);
    }
    if ((variant & 2) != 0) {
        cairn_sim_restart(cluster);
        cairn_sim_wait_for_leader(cluster);
    }
    cairn_sim_retry(cluster);
    cairn_sim_expect_length(cluster, 1 + CAIRN_OPEN_REQUESTS);
    cairn_sim_recover(cluster);
}

/* Answers are kept at the number of the request modulo 16. So the answer of the first request is
 * gone when a copy of it turns up after all the others. */
static void very_late_copy_is_not_applied(struct cairn_sim *cluster, unsigned variant)
{
    for (unsigned i = 0; i < 3 * (CAIRN_OPEN_REQUESTS + 2); i++) {
        cairn_sim_append(cluster);
    }
    if (variant == 1) {
        cairn_sim_compact(cluster);
        cairn_sim_run_for(cluster, 200);
        cairn_sim_restart(cluster);
        cairn_sim_wait_for_leader(cluster);
        cairn_sim_append(cluster);
    }
    cairn_sim_repeat_first_append(cluster);
    cairn_sim_run_for(cluster, 200);
    cairn_sim_recover(cluster);
}

static const struct test session_tests[] = {
    {"very_late_copy_is_not_applied",
     {.servers = 3},
     .script = very_late_copy_is_not_applied,
     .variants = 2,
     .situation = CAIRN_SIM_SAW_RETRY},

    {"every_server_answers", {.servers = 3}, .script = every_server_answers, .variants = 2},

    {"retry_gets_the_first_answer",
     {.servers = 3},
     .script = retry_gets_the_first_answer,
     .variants = 4,
     .situation = CAIRN_SIM_SAW_RETRY | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"open_requests_do_not_hide_each_other",
     {.servers = 3, .open_requests = 3},
     .script = open_requests_do_not_hide_each_other,
     .variants = 4,
     .situation = CAIRN_SIM_SAW_RETRY | CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"open_requests_are_applied_once",
     {.servers = 3,
      .open_requests = 3,
      .faults = CAIRN_SIM_LOSS | CAIRN_SIM_DELAY | CAIRN_SIM_CUT | CAIRN_SIM_POWER_LOSS |
                CAIRN_SIM_SNAPSHOT},
     .situation = CAIRN_SIM_SAW_RETRY | CAIRN_SIM_SAW_PASSED | CAIRN_SIM_SAW_NEW_LEADER |
                  CAIRN_SIM_SAW_SNAPSHOT_READ},

    {"retried_append_is_applied_once",
     {.servers = 3, .faults = CAIRN_SIM_LOSS | CAIRN_SIM_CUT | CAIRN_SIM_POWER_LOSS},
     .situation = CAIRN_SIM_SAW_RETRY | CAIRN_SIM_SAW_NEW_LEADER},

    {"snapshot_keeps_answered_requests",
     {.servers = 3,
      .faults = CAIRN_SIM_LOSS | CAIRN_SIM_DELAY | CAIRN_SIM_SNAPSHOT | CAIRN_SIM_POWER_LOSS},
     .situation = CAIRN_SIM_SAW_RETRY | CAIRN_SIM_SAW_SNAPSHOT_READ},
};

const struct suite session_suite = SUITE(session);
