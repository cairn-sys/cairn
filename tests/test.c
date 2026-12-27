/* SPDX-License-Identifier: Apache-2.0 */
#include "test.h"

struct cairn_sim_result test_run(const struct test *test, uint64_t seed, FILE *log)
{
    struct cairn_sim *cluster = cairn_sim_new(&test->options, seed, log);

    if (test->script != NULL) {
        test->script(cluster, (unsigned)(seed % test->variants));
    } else {
        cairn_sim_run_faults(cluster);
        cairn_sim_recover(cluster);
    }
    return cairn_sim_finish(cluster);
}
