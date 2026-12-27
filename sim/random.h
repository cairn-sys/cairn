/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_SIM_RANDOM_H
#define CAIRN_SIM_RANDOM_H

#include <stdbool.h>
#include <stdint.h>

/* SplitMix64. The same seed gives the same sequence on every platform. */
struct random {
    uint64_t state;
};

static inline uint64_t random_next(struct random *random)
{
    uint64_t z = (random->state += 0x9e3779b97f4a7c15u);

    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9u;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebu;
    return z ^ (z >> 31);
}

static inline uint64_t random_below(struct random *random, uint64_t limit)
{
    return random_next(random) % limit;
}

static inline bool random_one_in(struct random *random, uint64_t n)
{
    return random_below(random, n) == 0;
}

#endif
