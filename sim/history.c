/* SPDX-License-Identifier: Apache-2.0 */
#include "history.h"

static size_t position_of(const uint64_t *log, size_t length, uint64_t command)
{
    for (size_t i = 0; i < length; i++) {
        if (log[i] == command) {
            return i + 1;
        }
    }
    return 0;
}

/* The final log fixes the order of the appends. Walk through it and let every
 * append take effect as early as it can: after it was called, after the append
 * before it, and after the last read that did not see it. */
const char *cairn_sim_history_check(const struct operation *operations, size_t count,
                                    const uint64_t *log, size_t length)
{
    uint64_t earliest = 0;

    for (size_t i = 0; i < count; i++) {
        const struct operation *op = &operations[i];

        if (op->end == 0) {
            continue;
        }
        if (op->command != 0 &&
            (op->length == 0 || position_of(log, length, op->command) != op->length)) {
            return "an append was answered with a position it does not have";
        }
        if (op->length > length) {
            return "a read returned more than the log ever held";
        }
    }
    for (size_t seen = 0; seen <= length; seen++) {
        uint64_t after_reads = earliest;
        uint64_t called = UINT64_MAX;
        uint64_t deadline = UINT64_MAX;

        for (size_t i = 0; i < count; i++) {
            const struct operation *op = &operations[i];

            if (op->command == 0 && op->end != 0 && op->length == seen) {
                if (op->end < earliest) {
                    return "a read returned a command before it was appended";
                }
                if (after_reads < op->call) {
                    after_reads = op->call;
                }
            }
            if (seen < length && op->command == log[seen]) {
                called = op->call;
                deadline = op->end != 0 ? op->end : UINT64_MAX;
            }
        }
        if (seen == length) {
            break;
        }
        if (called == UINT64_MAX) {
            return "the log holds a command that nobody sent";
        }
        if (position_of(log, seen, log[seen]) != 0) {
            return "the log holds a command twice";
        }
        earliest = called > after_reads ? called : after_reads;
        if (earliest > deadline) {
            return "a read missed a command that had been answered before";
        }
    }
    return NULL;
}
