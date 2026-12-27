/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_SIM_HISTORY_H
#define CAIRN_SIM_HISTORY_H

#include <stddef.h>
#include <stdint.h>

/* What clients saw of one append-only log that starts empty. */
struct operation {
    uint64_t call;    /* when it started */
    uint64_t end;     /* when it was answered, or 0 */
    uint64_t command; /* the command appended, or 0 for a read */
    uint64_t length;  /* the position answered, or the length read */
};

/* Checks that some order of the operations explains every answer, and that an
 * operation answered before another one started comes first in that order.
 * The log holds the commands in their final order, each of them once. Reads
 * return a prefix of it. An append without an answer may have taken effect.
 *
 * Returns NULL if there is such an order, or what rules it out. */
const char *cairn_sim_history_check(const struct operation *operations, size_t count,
                                    const uint64_t *log, size_t length);

#endif
