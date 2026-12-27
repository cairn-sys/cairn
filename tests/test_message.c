/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* The network loses, repeats, delays, reorders and damages messages. None of
 * that is worse than losing them. */

static const struct test message_tests[] = {
    {"late_and_repeated_messages_do_no_harm",
     {.servers = 3, .faults = CAIRN_SIM_DELAY | CAIRN_SIM_LOSS},
     .situation = CAIRN_SIM_SAW_LATE_MESSAGE | CAIRN_SIM_SAW_RETRY},

    {"corrupt_message_is_ignored",
     {.servers = 3, .faults = CAIRN_SIM_CORRUPTION | CAIRN_SIM_CUT},
     .situation = CAIRN_SIM_SAW_BAD_MESSAGE},

    {"short_message_is_ignored",
     {.servers = 3, .faults = CAIRN_SIM_CORRUPTION | CAIRN_SIM_DELAY},
     .situation = CAIRN_SIM_SAW_BAD_MESSAGE | CAIRN_SIM_SAW_LATE_MESSAGE},
};

const struct suite message_suite = SUITE(message);
