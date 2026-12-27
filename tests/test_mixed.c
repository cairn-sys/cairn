/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

/* Several kinds of faults in one run, drawn by chance. They find what nobody
 * thought of. The other groups say what went wrong. */

static const struct test mixed_tests[] = {
    {"mixed_faults_with_large_commands",
     {.servers = 3, .command_max = 4096, .faults = CAIRN_SIM_MIXED_FAULTS},
     .situation = CAIRN_SIM_SAW_REPAIR | CAIRN_SIM_SAW_SNAPSHOT_READ | CAIRN_SIM_SAW_SPACE_REUSED},

    {"mixed_faults_with_3_servers",
     {.servers = 3, .faults = CAIRN_SIM_MIXED_FAULTS},
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_FAILED_SYNC |
                  CAIRN_SIM_SAW_BAD_MESSAGE | CAIRN_SIM_SAW_SPACE_REUSED | CAIRN_SIM_SAW_TRANSFER},

    {"mixed_faults_with_4_servers",
     {.servers = 4, .faults = CAIRN_SIM_MIXED_FAULTS},
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_DAMAGE},

    {"mixed_faults_with_5_servers",
     {.servers = 5, .faults = CAIRN_SIM_MIXED_FAULTS},
     .situation = CAIRN_SIM_SAW_NEW_LEADER | CAIRN_SIM_SAW_DAMAGE | CAIRN_SIM_SAW_TWO_DAMAGED},
};

const struct suite mixed_suite = SUITE(mixed);
