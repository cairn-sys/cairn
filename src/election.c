/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

bool cairn_is_majority(uint32_t servers, uint32_t members)
{
    return 2 * __builtin_popcount(servers & members) > __builtin_popcount(members);
}

uint32_t cairn_self(const struct cairn_replica *r) { return (uint32_t)1 << r->config.server; }

bool cairn_may_speak(const struct cairn_replica *r) { return r->ballot_at <= r->synced; }

void cairn_stop(struct cairn_replica *r)
{
    r->stopped = true;
    r->host.stop(r->host.context);
}

void cairn_reset_deadline(struct cairn_replica *r)
{
    uint64_t timeout = r->config.election_timeout;

    /* life is fixed at open. A step does not draw again. */
    r->deadline = r->now + timeout + r->life % timeout;
}

static void enter_term(struct cairn_replica *r, uint64_t term, uint32_t vote)
{
    r->term = term;
    r->vote = vote;
    r->leader = NOBODY;
    r->checked = r->heard_round = 0;
    r->tells_vote = r->owes_acknowledgement = false;
    cairn_storage_put_ballot(r);
}

void cairn_follow(struct cairn_replica *r, uint64_t term)
{
    if (r->role == LEADER) {
        cairn_stop_leading(r);
        r->leader = NOBODY;
        cairn_reset_deadline(r);
    }
    if (r->role != FOLLOWER) {
        r->tells_vote = false; /* it voted for itself */
    }
    r->role = FOLLOWER;
    r->asks = false;
    if (term > r->term) {
        enter_term(r, term, NOBODY);
    }
}

static void stand(struct cairn_replica *r)
{
    r->asks = false;
    r->role = CANDIDATE;
    r->votes = cairn_self(r);
    enter_term(r, r->term + 1, r->config.server);
    r->tells_vote = true;
    cairn_reset_deadline(r);
}

static struct message end_of_log(const struct cairn_replica *r, enum kind kind)
{
    return (struct message){
        .kind = kind, .index = r->last, .index_term = cairn_log_term(r, r->last)};
}

void cairn_try_to_stand(struct cairn_replica *r)
{
    struct message question = end_of_log(r, ASK_IF_ELECTED);

    cairn_reset_deadline(r);
    if (!cairn_log_is_whole(r)) {
        /* No leader came to repair this server. Others can only rule out that the bad entry was
         * committed once they are in a newer term than the end of this log. */
        if (!r->image_missing && question.index_term == r->term) {
            cairn_follow(r, r->term + 1);
        }
        return;
    }
    /* A server whose removal is not committed yet may be needed to commit it. */
    if (r->lost || ((r->members | cairn_log_members(r, r->commit)) & cairn_self(r)) == 0) {
        return;
    }
    /* It asks first whether it would win, so that a server that was cut off disturbs nobody. */
    r->asks = true;
    r->supporters = cairn_self(r);
    if (cairn_is_majority(r->supporters, r->members)) {
        stand(r);
        return;
    }
    question.term = r->term + 1;
    cairn_send_to_members(r, question);
}

void cairn_election_synced(struct cairn_replica *r)
{
    if (!r->tells_vote || !cairn_may_speak(r)) {
        return;
    }
    r->tells_vote = false;
    if (r->role != CANDIDATE) {
        cairn_send(r, r->vote, (struct message){.kind = VOTE, .flags = YES});
        return;
    }
    cairn_send_to_members(r, end_of_log(r, ASK_VOTE));
    if (cairn_is_majority(r->votes, r->members)) {
        cairn_lead(r);
    }
}

/* Whether the candidate has all that this server may have helped to commit. */
static bool is_up_to_date(const struct cairn_replica *r, const struct message *m)
{
    uint64_t term = cairn_log_term(r, r->last);

    return m->index_term > term || (m->index_term == term && m->index >= r->last);
}

void cairn_on_ask_if_elected(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    bool has_leader = r->role == LEADER ||
                      (r->leader_at > 0 && r->now < r->leader_at + r->config.election_timeout);
    bool yes = m->term > r->term && !has_leader && !r->lost && is_up_to_date(r, m);

    cairn_send(r, from,
               (struct message){.kind = WOULD_ELECT, .flags = yes ? YES : 0, .index = m->term});
}

void cairn_on_would_elect(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    if (r->asks && (m->flags & YES) != 0 && m->index == r->term + 1) {
        r->supporters |= (uint32_t)1 << from;
        if (cairn_is_majority(r->supporters, r->members)) {
            stand(r);
        }
    }
}

void cairn_on_ask_vote(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    /* The logs are compared even if this server has voted for the candidate already. */
    bool yes = m->term == r->term && !r->lost && (r->vote == NOBODY || r->vote == from) &&
               is_up_to_date(r, m);

    if (yes) {
        cairn_reset_deadline(r);
        if (r->vote == NOBODY) {
            r->vote = from;
            cairn_storage_put_ballot(r);
        }
        if (!cairn_may_speak(r)) {
            r->tells_vote = true;
            return;
        }
    }
    cairn_send(r, from, (struct message){.kind = VOTE, .flags = yes ? YES : 0});
}

void cairn_on_vote(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    if (r->role == CANDIDATE && m->term == r->term && (m->flags & YES) != 0) {
        r->votes |= (uint32_t)1 << from;
        if (cairn_is_majority(r->votes, r->members)) {
            cairn_lead(r);
        }
    }
}

void cairn_on_take_over(struct cairn_replica *r, const struct message *m)
{
    if (m->term == r->term && r->role == FOLLOWER && cairn_log_is_whole(r) && !r->lost &&
        (r->members & cairn_self(r)) != 0) {
        stand(r);
    }
}
