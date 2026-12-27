/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

/* Says how far the log agrees with the leader's, but only as far as it is on disk and readable:
 * a name alone is not a copy. */
static void acknowledge(struct cairn_replica *r)
{
    uint64_t confirmed = cairn_storage_confirmed(r);
    uint64_t index = r->checked < confirmed ? r->checked : confirmed;

    r->owes_acknowledgement =
        !cairn_may_speak(r) || (index < r->checked && (r->dirty || r->issued != r->synced));
    cairn_send(r, r->leader,
               (struct message){
                   .kind = ACKNOWLEDGE, .flags = YES, .index = index, .round = r->heard_round});
}

void cairn_follower_synced(struct cairn_replica *r)
{
    if (r->owes_acknowledgement && r->leader != NOBODY) {
        acknowledge(r);
    }
}

/* Returns whether the sender leads the current term. If not, it learns of the newer one. */
static bool hear_leader(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    if (m->term < r->term || r->role == LEADER) {
        cairn_send(r, from, (struct message){.kind = ACKNOWLEDGE});
        return false;
    }
    cairn_follow(r, r->term);
    cairn_reset_deadline(r);
    r->leader = from;
    r->leader_at = r->now;
    r->heard_round = m->round > r->heard_round ? m->round : r->heard_round;
    return true;
}

/* A server that lost its disk has forgotten what it voted for and acknowledged. So it takes part
 * only under a new number, once an entry that names this number is committed. */
static void come_back(struct cairn_replica *r, uint64_t recorded)
{
    if (r->incarnation == 0 || r->incarnation < recorded) {
        /* The leader may have missed one, so counting up is not enough. */
        r->incarnation =
            ((recorded >> 32) + 1) << 32 | (r->host.random(r->host.context) & UINT32_MAX);
        cairn_storage_put_ballot(r);
    } else if (cairn_log_incarnation(r, r->commit, r->config.server) == r->incarnation) {
        /* It follows this leader, so it must not vote for another one in this term. */
        r->lost = false;
        r->vote = r->leader;
        cairn_storage_put_ballot(r);
        r->repaired_at = r->ballot_at;
    }
}

/* Where the logs may agree, seen from here. Terms never fall along a log. */
static uint64_t guess(const struct cairn_replica *r, const struct message *m)
{
    uint64_t index = m->index - 1 < r->last ? m->index - 1 : r->last;

    while (index > r->commit && cairn_log_term(r, index) > m->index_term) {
        index--;
    }
    return index;
}

void cairn_on_append(struct cairn_replica *r, uint32_t from, const struct packet *packet)
{
    const struct message *m = &packet->message;
    const uint8_t *command = packet->bytes;
    uint64_t end = m->index + m->count;

    if (!hear_leader(r, from, m)) {
        return;
    }
    if (m->index >= r->image.index && !cairn_log_has(r, m->index, m->index_term)) {
        cairn_send(
            r, from,
            (struct message){.kind = ACKNOWLEDGE, .index = guess(r, m), .round = r->heard_round});
        return;
    }
    for (uint64_t i = 0; i < m->count; i++) {
        const struct name *name = &packet->names[i];

        if (cairn_log_has(r, name->index, name->term)) {
            cairn_log_repair(r, name, command);
        } else if (name->index > r->commit) {
            cairn_log_put(r, name, command);
        } else if (name->index > r->image.index) {
            cairn_stop(r); /* two committed entries at one place */
            return;
        }
        command += name->size;
    }
    r->checked = end > r->checked ? end : r->checked;
    end = m->commit < end ? m->commit : end;
    r->commit = end > r->commit ? end : r->commit;
    cairn_log_apply(r);
    if (r->lost) {
        come_back(r, m->recorded);
    }
    r->owes_acknowledgement = true;
    if (m->count == 0 || r->durable >= r->checked || (!r->dirty && r->issued == r->synced)) {
        acknowledge(r);
    }
}

void cairn_on_install(struct cairn_replica *r, uint32_t from, const struct packet *packet)
{
    const struct message *m = &packet->message;

    if (!hear_leader(r, from, m) || !cairn_install(r, &packet->image, packet->bytes)) {
        return;
    }
    r->checked = packet->image.index > r->checked ? packet->image.index : r->checked;
    if (r->lost) {
        come_back(r, m->recorded);
    }
    acknowledge(r);
}
