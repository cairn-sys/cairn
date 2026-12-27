/* SPDX-License-Identifier: Apache-2.0 */
#include "cairn/replica.h"
#include "test.h"

/* What a caller may ask for. */

static bool opens(struct cairn_config config)
{
    static const struct cairn_host unused;
    struct cairn_replica *replica = cairn_open(&config, &unused);

    if (replica != NULL) {
        cairn_close(replica);
    }
    return replica != NULL;
}

/* None of these could ever work, so cairn_open must say so. */
static void impossible_settings_are_refused(struct cairn_sim *cluster, unsigned variant)
{
    const struct cairn_config good = {.server = 0,
                                      .members = 7,
                                      .version = CAIRN_VERSION,
                                      .election_timeout = 40,
                                      .heartbeat_interval = 8,
                                      .command_max = 256,
                                      .state_max = 1000,
                                      .clients = 3,
                                      .storage = CAIRN_STORAGE_MIN(256, 1000, 3),
                                      .is_new = 1};
    struct cairn_config bad = good;

    cairn_sim_append(cluster); /* with good settings it works */
    switch (variant) {
    case 0:
        bad.server = 32;
        break;
    case 1:
        bad.members = 0;
        break;
    case 2:
        bad.election_timeout = 0;
        break;
    case 3:
        bad.heartbeat_interval = 0;
        break;
    case 4:
        bad.heartbeat_interval = bad.election_timeout;
        break;
    case 5:
        bad.version = 0;
        break;
    case 6:
        bad.version = CAIRN_VERSION + 1;
        break;
    case 7:
        bad.clients = 0;
        break;
    case 8:
        bad.command_max = UINT64_MAX / 64 + 1; /* what it needs does not fit 64 bits */
        break;
    default:
        bad.storage--;
        break;
    }
    cairn_sim_expect(cluster, !opens(bad), "impossible settings were accepted");
    cairn_sim_recover(cluster);
}

static const struct test interface_tests[] = {
    {"impossible_settings_are_refused",
     {.servers = 3},
     .script = impossible_settings_are_refused,
     .variants = 10},
};

const struct suite interface_suite = SUITE(interface);
