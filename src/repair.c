/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

/* An entry with an unreadable command was damaged, or a power cut hit it while it was written.
 * In the second case it was never acknowledged, and nobody else may have it. So the server asks
 * the others, and drops the entry only if nobody can have committed it. */

static uint32_t minority(uint32_t members)
{
    return ((uint32_t)__builtin_popcount(members) - 1) / 2;
}

static uint32_t count(uint32_t servers) { return (uint32_t)__builtin_popcount(servers); }

/* Whether nobody can have committed the first unreadable entry. Only the members at its place
 * matter: a leader changes them only once it has committed all that stands before. */
static bool may_drop(const struct cairn_replica *r)
{
    uint32_t members = cairn_log_members(r, r->missing);
    uint32_t bad = count(members & r->answers.bad);
    uint32_t silent = count(members & ~(r->answers.absent | r->answers.bad));
    uint32_t lost = count(members & r->answers.gone);
    uint32_t proved = count(r->answers.proved);
    uint32_t faults = count(members) > 4 ? minority(members) : 1;

    if (r->answers.decided || r->missing <= r->commit ||
        cairn_log_find(r, r->last, MEMBERS) > r->missing) {
        return false;
    }
    if (members == cairn_self(r)) {
        return r->missing > r->proved; /* or it would not have confirmed it */
    }
    if (proved > 1 && proved > minority(members)) {
        return false;
    }
    /* Silent servers can have acknowledged it, and so can those with a bad copy, if it was good
     * once. But no more disks than `faults` go bad, and a lost one is among them. */
    faults -= lost < faults ? lost : faults;
    return 2 * (silent + (bad < faults ? bad : faults)) <= count(members);
}

/* Starts to collect answers, if what they are about has changed. */
static void begin_answers(struct cairn_replica *r)
{
    uint64_t term = cairn_log_term(r, r->missing);
    uint64_t last_term = cairn_log_term(r, r->last);

    if (r->answers.index == r->missing && r->answers.term == term &&
        r->answers.last_term == last_term) {
        return;
    }
    memset(&r->answers, 0, sizeof(r->answers));
    r->answers.index = r->missing;
    r->answers.term = term;
    r->answers.last_term = last_term;
    r->answers.bad = cairn_self(r);
    r->answers.proved = r->missing <= r->proved ? cairn_self(r) : 0;
}

void cairn_ask_for_repair(struct cairn_replica *r)
{
    struct message question = {.kind = r->image_missing ? ASK_IMAGE : ASK_ENTRY,
                               .index = r->image_missing ? r->image.index : r->missing};
    uint32_t others, skip;

    if (cairn_log_is_whole(r) || r->now < r->asks_at) {
        return;
    }
    r->asks_at = r->now + r->config.heartbeat_interval;
    if (!r->image_missing) {
        begin_answers(r);
        /* The only member has nobody to ask. */
        if (cairn_log_members(r, r->missing) == cairn_self(r) && may_drop(r)) {
            cairn_log_drop(r, r->missing);
            return;
        }
    }
    others =
        (r->members | cairn_log_members(r, question.index) | r->config.members) & ~cairn_self(r);
    if (others == 0) {
        return;
    }
    for (skip = (uint32_t)(r->host.random(r->host.context) % count(others)); skip > 0; skip--) {
        others &= others - 1;
    }
    question.index_term = cairn_log_term(r, question.index);
    cairn_send(r, (uint32_t)__builtin_ctz(others), question);
}

/* Returns false if the answer has to wait until more of the log is on disk. */
static bool answer(struct cairn_replica *r, uint32_t to, uint64_t index, uint64_t term)
{
    struct message reply = {.kind = CANNOT_GIVE, .index = index, .index_term = term};
    bool is_settled = index <= r->durable || (!r->dirty && r->issued == r->synced);

    if (!cairn_may_speak(r)) {
        return false;
    }
    if (!r->lost && index <= r->image.index) {
        if (!r->image_missing) {
            cairn_send_image(r, to, (struct message){.kind = GIVE_IMAGE});
        }
        return true;
    }
    if (!is_settled) {
        return false;
    }
    if (!r->lost && cairn_log_has(r, index, term)) {
        if (!cairn_log_at(r, index)->missing) {
            reply.kind = GIVE_ENTRIES;
            cairn_send_entries(r, to, reply, index, r->last);
            return true;
        }
        reply.flags = SAME_NAME | (index <= r->proved ? WAS_DURABLE : 0) |
                      (index <= r->commit ? IS_DECIDED : 0);
    }
    cairn_send(r, to, reply);
    return true;
}

void cairn_on_ask(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    if (m->kind == ASK_IMAGE && !r->lost && m->index > r->image.index) {
        cairn_ask_for_snapshot(r); /* there is no newer one, but soon there will be */
        return;
    }
    r->asked[from].index = answer(r, from, m->index, m->index_term) ? 0 : m->index;
    r->asked[from].term = m->index_term;
}

void cairn_repair_synced(struct cairn_replica *r)
{
    for (uint32_t i = 0; i < SERVERS; i++) {
        if (r->asked[i].index > 0 && answer(r, i, r->asked[i].index, r->asked[i].term)) {
            r->asked[i].index = 0;
        }
    }
}

void cairn_on_give_entries(struct cairn_replica *r, const struct packet *packet)
{
    const uint8_t *command = packet->bytes;
    uint64_t missing = r->missing;

    for (uint64_t i = 0; i < packet->message.count; i++) {
        cairn_log_repair(r, &packet->names[i], command);
        command += packet->names[i].size;
    }
    if (r->missing != missing) {
        r->asks_at = r->now; /* go on at once */
    }
    cairn_log_apply(r);
}

void cairn_on_cannot_give(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    uint32_t server = (uint32_t)1 << from;

    if (r->image_missing || r->missing == 0 || m->index != r->missing ||
        m->index_term != cairn_log_term(r, r->missing)) {
        return;
    }
    begin_answers(r);
    /* This server may have acknowledged its whole log to the leader of its last entry. That one
     * can still commit it with anybody who has not gone on to a newer term. */
    if (m->term <= r->answers.last_term) {
        return;
    }
    r->answers.gone &= ~server;
    r->answers.absent &= ~server;
    if ((m->flags & LOST) != 0) {
        r->answers.gone |= server;
        r->answers.bad &= ~server;
    } else if ((m->flags & SAME_NAME) != 0) {
        r->answers.bad |= server;
    } else {
        r->answers.absent |= server;
        r->answers.bad &= ~server;
    }
    r->answers.proved |= (m->flags & WAS_DURABLE) != 0 ? server : 0;
    r->answers.decided |= (m->flags & IS_DECIDED) != 0;
    if (may_drop(r)) {
        cairn_log_drop(r, r->missing);
    }
}
