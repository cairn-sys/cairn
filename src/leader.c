/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

/* Entries that may be on their way to one server. */
enum { WINDOW = 16 * BATCH };

static bool is_peer(const struct cairn_replica *r, uint32_t server)
{
    return (r->members >> server & 1) != 0 && server != r->config.server;
}

/* The highest value that a majority of the members has reached. */
static uint64_t reached(const struct cairn_replica *r, const uint64_t values[SERVERS])
{
    uint64_t best = 0;

    for (uint32_t i = 0; i < SERVERS; i++) {
        uint32_t servers = 0;

        if ((r->members >> i & 1) == 0 || values[i] <= best) {
            continue;
        }
        for (uint32_t k = 0; k < SERVERS; k++) {
            servers |= (uint32_t)(values[k] >= values[i]) << k;
        }
        if (cairn_is_majority(servers, r->members)) {
            best = values[i];
        }
    }
    return best;
}

/* ---- Sending the log ---- */

static void send_snapshot(struct cairn_replica *r, uint32_t to)
{
    struct peer *peer = &r->peers[to];

    if (r->now >= peer->installs_until && cairn_storage_can_switch(r) && cairn_may_speak(r)) {
        peer->installs_until = r->now + r->config.election_timeout;
        cairn_send_image(r, to,
                         (struct message){.kind = INSTALL,
                                          .recorded = cairn_log_incarnation(r, r->last, to),
                                          .round = r->round});
    }
}

/* Sends what comes next, as far as this server has it on disk, or nothing but a sign of life. */
static uint64_t send_next(struct cairn_replica *r, uint32_t to)
{
    struct peer *peer = &r->peers[to];
    bool needs_snapshot = peer->next <= r->image.index;
    uint64_t before = needs_snapshot ? r->image.index : peer->next - 1;
    uint64_t count =
        cairn_send_entries(r, to,
                           (struct message){.kind = APPEND,
                                            .index = before,
                                            .index_term = cairn_log_term(r, before),
                                            .recorded = cairn_log_incarnation(r, r->last, to),
                                            .commit = r->commit,
                                            .round = r->round},
                           before + 1, needs_snapshot ? before : r->durable);

    peer->next += count;
    return count;
}

/* Keeps enough on its way to a server that lacks entries. */
static void feed(struct cairn_replica *r, uint32_t to)
{
    struct peer *peer = &r->peers[to];

    if (peer->next <= r->image.index) {
        send_snapshot(r, to);
        return;
    }
    while (peer->next <= r->durable && peer->next <= peer->has + WINDOW) {
        if (send_next(r, to) == 0 || peer->probes) {
            return;
        }
    }
}

static void send_heartbeats(struct cairn_replica *r)
{
    r->heartbeat = r->now + r->config.heartbeat_interval;
    for (uint32_t server = 0; server < SERVERS; server++) {
        struct peer *peer = &r->peers[server];

        if (!is_peer(r, server)) {
            continue;
        }
        if (peer->has == peer->had && peer->next > peer->has + 1 && peer->next > r->image.index) {
            /* No progress, so something was lost. */
            peer->next = peer->probes ? peer->next : peer->has + 1;
            peer->probes = true;
        }
        peer->had = peer->has;
        if (peer->next <= r->image.index) {
            send_snapshot(r, server);
        }
        send_next(r, server);
    }
}

/* ---- Reads ---- */

static bool is_asked(const struct cairn_replica *r)
{
    const struct read *last = &r->reads[(r->read_head + r->read_count - 1) % r->read_capacity];

    return r->read_count == 0 || last->round <= r->round;
}

static void send_to_all(struct cairn_replica *r)
{
    for (uint32_t server = 0; server < SERVERS; server++) {
        if (is_peer(r, server)) {
            send_next(r, server);
        }
    }
}

/* Asks all others whether this server still leads. */
static void ask_round(struct cairn_replica *r)
{
    r->round++;
    send_to_all(r);
}

static uint64_t confirmed(const struct cairn_replica *r)
{
    uint64_t rounds[SERVERS];

    for (uint32_t i = 0; i < SERVERS; i++) {
        rounds[i] = i == r->config.server ? r->round : r->peers[i].round;
    }
    return reached(r, rounds);
}

static void answer_reads(struct cairn_replica *r)
{
    uint64_t round = r->read_count > 0 ? confirmed(r) : 0;

    while (r->read_count > 0) {
        const struct read *read = &r->reads[r->read_head];

        if (read->round > round || read->index > r->applied) {
            break;
        }
        r->read_head = (r->read_head + 1) % r->read_capacity;
        r->read_count--;
        r->host.answer(r->host.context, read->client, read->request, CAIRN_DONE, r->position);
    }
    if (!is_asked(r) && round == r->round) {
        ask_round(r); /* one question for all that came meanwhile */
    }
}

void cairn_read(struct cairn_replica *r, uint64_t client, uint64_t request)
{
    struct read *read;

    if (r->stopped) {
        return;
    }
    /* Only with an entry of its own term does a leader know all that was committed before. */
    if (r->role != LEADER || client == 0 || cairn_log_term(r, r->commit) != r->term ||
        r->read_count == r->read_capacity) {
        r->host.answer(r->host.context, client, request, CAIRN_TRY_OTHER, 0);
        return;
    }
    read = &r->reads[(r->read_head + r->read_count++) % r->read_capacity];
    *read = (struct read){
        .client = client, .request = request, .index = r->commit, .round = r->round + 1};
    if (r->read_count == 1 || confirmed(r) == r->round) {
        ask_round(r);
    }
    answer_reads(r);
}

/* ---- Leading ---- */

void cairn_lead(struct cairn_replica *r)
{
    if (!cairn_storage_room(r, 1, 0)) {
        cairn_follow(r, r->term);
        return;
    }
    r->role = LEADER;
    r->leader = r->config.server;
    r->hands_to = NOBODY;
    r->changes_to = 0;
    for (uint32_t i = 0; i < SERVERS; i++) {
        r->peers[i] = (struct peer){.next = r->last + 1, .probes = true, .heard_at = r->now};
    }
    cairn_log_add_change(r, NOTHING, 0);
    send_heartbeats(r);
}

void cairn_stop_leading(struct cairn_replica *r)
{
    for (; r->read_count > 0; r->read_count--) {
        const struct read *read = &r->reads[r->read_head];

        r->read_head = (r->read_head + 1) % r->read_capacity;
        r->host.answer(r->host.context, read->client, read->request, CAIRN_TRY_OTHER, 0);
    }
    for (uint64_t i = 0; i < r->config.clients; i++) {
        for (unsigned slot = 0; slot < OPEN; slot++) {
            uint64_t request = r->waiting[i][slot];

            r->waiting[i][slot] = 0;
            if (request > 0) {
                r->host.answer(r->host.context, i + 1, request, CAIRN_TRY_OTHER, 0);
            }
        }
    }
}

static bool may_change(const struct cairn_replica *r);

/* Only once the whole log is committed, including an entry of this term. So whoever sees a set
 * after an entry knows that the entry is committed, and two sets with one server more or less
 * have majorities that meet. */
static void change_members(struct cairn_replica *r)
{
    uint32_t added = r->changes_to & ~r->members;

    if (r->changes_to == 0 || r->commit != r->last || !may_change(r) ||
        !cairn_storage_room(r, 1, 0)) {
        return;
    }
    if (added != 0) { /* most likely it has nothing yet */
        r->peers[__builtin_ctz(added)] =
            (struct peer){.next = r->image.index + 1, .probes = true, .heard_at = r->now};
    }
    cairn_log_add_change(r, MEMBERS, r->changes_to);
    r->changes_to = 0;
}

/* An entry of an older term may be on a majority and still get lost. So only one of this term is
 * counted, and it commits those before it. */
static void advance(struct cairn_replica *r)
{
    uint64_t copies[SERVERS], index, taken = r->taken.index;

    for (uint32_t i = 0; i < SERVERS; i++) {
        copies[i] = i == r->config.server ? cairn_storage_confirmed(r) : r->peers[i].counts;
    }
    index = reached(r, copies);
    index = index < r->durable ? index : r->durable;
    if (index <= r->commit || cairn_log_term(r, index) != r->term ||
        r->durable < cairn_log_find(r, r->last, MEMBERS)) {
        return;
    }
    r->commit = index;
    cairn_log_apply(r);
    if (r->taken.index != taken) {
        send_to_all(r); /* so that they take the same snapshot now, and the log can shrink */
    }
    if (((r->members | cairn_log_members(r, r->commit)) & cairn_self(r)) == 0) {
        cairn_follow(r, r->term); /* it was removed, and that is committed */
        return;
    }
    change_members(r);
}

void cairn_leader_synced(struct cairn_replica *r)
{
    advance(r);
    for (uint32_t server = 0; server < SERVERS && r->role == LEADER; server++) {
        if (is_peer(r, server)) {
            feed(r, server);
        }
    }
    answer_reads(r);
}

void cairn_on_acknowledge(struct cairn_replica *r, uint32_t from, const struct message *m,
                          bool counts)
{
    struct peer *peer = &r->peers[from];

    if (r->role != LEADER || m->term != r->term) {
        return;
    }
    if (counts) {
        peer->heard_at = r->now;
        peer->round = m->round > peer->round ? m->round : peer->round;
    }
    peer->lost_as = (m->flags & LOST) != 0 ? m->incarnation : 0;
    if ((m->flags & YES) == 0 || (!counts && m->index < peer->has)) {
        peer->has = m->index < peer->has ? m->index : peer->has;
        peer->next = m->index + 1 < peer->next ? m->index + 1 : peer->next;
        peer->probes = true;
    } else {
        peer->has = m->index > peer->has ? m->index : peer->has;
        peer->next = peer->next > peer->has ? peer->next : peer->has + 1;
        peer->probes = false;
    }
    if (!counts) {
        peer->counts = 0;
    } else if ((m->flags & YES) != 0 && m->index > peer->counts) {
        peer->counts = m->index;
        advance(r);
    }
    if (r->role == LEADER) {
        feed(r, from);
        answer_reads(r);
    }
}

static void ask_for_snapshot_in_time(struct cairn_replica *r)
{
    if (r->applied > r->image.index && cairn_storage_wants_snapshot(r)) {
        cairn_ask_for_snapshot(r);
    }
}

/* Records that a server which lost its disk is a new one from here on. */
static void replace_lost_servers(struct cairn_replica *r)
{
    for (uint32_t server = 0; server < SERVERS; server++) {
        uint64_t incarnation = r->peers[server].lost_as;

        if (incarnation > cairn_log_incarnation(r, r->last, server) &&
            cairn_storage_room(r, 1, 0)) {
            cairn_log_add_change(r, REPLACED + server, incarnation);
        }
    }
}

/* The last change of members and version is committed, and so is an entry of this term. */
static bool may_change(const struct cairn_replica *r)
{
    return cairn_log_term(r, r->commit) == r->term &&
           cairn_log_find(r, r->last, MEMBERS) <= r->commit &&
           cairn_log_find(r, r->last, IN_VERSION) <= r->commit;
}

/* A majority would be enough to go on. But the servers that do not know the version would be out
 * at once, and one more failure would stop everything. So every member has to know it. */
static void use_newer_version(struct cairn_replica *r)
{
    uint64_t version = r->config.version;

    for (uint32_t server = 0; server < SERVERS; server++) {
        if (is_peer(r, server) && r->knows[server] < version) {
            version = r->knows[server];
        }
    }
    if (version > cairn_log_version(r, r->last) && may_change(r) && cairn_storage_room(r, 1, 0)) {
        cairn_log_add_change(r, IN_VERSION, version);
    }
}

void cairn_lead_on(struct cairn_replica *r)
{
    uint32_t heard = cairn_self(r);

    for (uint32_t i = 0; i < SERVERS; i++) {
        heard |= (uint32_t)(r->now < r->peers[i].heard_at + r->config.election_timeout) << i;
    }
    if (!cairn_is_majority(heard, r->members)) {
        cairn_follow(r, r->term); /* so that its clients try others */
        return;
    }
    if (r->now >= r->hands_until) {
        r->hands_to = NOBODY;
    }
    if (r->now >= r->changes_until) {
        r->changes_to = 0;
    }
    if (r->now < r->heartbeat) {
        return;
    }
    replace_lost_servers(r);
    use_newer_version(r);
    ask_for_snapshot_in_time(r);
    r->round += !is_asked(r);
    send_heartbeats(r);
    if (r->hands_to != NOBODY && r->peers[r->hands_to].counts == r->last) {
        cairn_send(r, r->hands_to, (struct message){.kind = TAKE_OVER});
    }
}

/* ---- What the host asks for ---- */

void cairn_append(struct cairn_replica *r, uint64_t client, uint64_t request, uint64_t first_open,
                  const void *command, size_t size)
{
    uint64_t slot = request % OPEN, index;
    bool is_possible = client > 0 && client <= r->config.clients && first_open > 0 &&
                       request >= first_open && request - first_open < OPEN &&
                       size <= r->config.command_max;

    if (r->stopped) {
        return;
    }
    if (is_possible) {
        const struct client *known = &r->clients[client - 1];

        if (known->done[slot].request == request) {
            r->host.answer(r->host.context, client, request, CAIRN_DONE,
                           known->done[slot].position);
            return;
        }
        if (request < known->first_open) {
            return; /* a late copy: the client said that it has the answer */
        }
    }
    if (!is_possible || r->role != LEADER || r->hands_to != NOBODY || r->changes_to != 0) {
        r->host.answer(r->host.context, client, request, CAIRN_TRY_OTHER, 0);
        return;
    }
    index = r->logged[client - 1][slot];
    if (index <= r->applied || index > r->last || cairn_log_at(r, index)->name.client != client ||
        cairn_log_at(r, index)->name.request != request) {
        const struct name name = {.index = r->last + 1,
                                  .term = r->term,
                                  .client = client,
                                  .request = request,
                                  .first_open = first_open,
                                  .size = size,
                                  .sum = cairn_hash(0, command, size)};

        if (cairn_storage_is_half_full(r, cairn_storage_pad(size)) ||
            !cairn_storage_room(r, 1, cairn_storage_pad(size))) {
            r->host.answer(r->host.context, client, request, CAIRN_TRY_OTHER, 0);
            return;
        }
        cairn_log_put(r, &name, command);
        ask_for_snapshot_in_time(r);
        cairn_storage_flush(r);
    }
    r->waiting[client - 1][slot] = request;
}

/* One server at a time, so that any two majorities have a server in common. */
void cairn_change(struct cairn_replica *r, uint32_t members)
{
    uint32_t added = members & ~r->members;
    uint32_t server = added != 0 ? (uint32_t)__builtin_ctz(added) : 0;

    if (r->stopped || r->role != LEADER || r->hands_to != NOBODY || r->changes_to != 0 ||
        members == 0 || __builtin_popcount(members ^ r->members) != 1) {
        return;
    }
    if (added != 0 && cairn_log_version(r, r->last) > 1 &&
        r->knows[server] < cairn_log_version(r, r->last)) {
        cairn_send(r, server, (struct message){.kind = ASK_VERSION});
        return;
    }
    r->changes_to = members;
    r->changes_until = r->now + r->config.election_timeout;
    change_members(r);
    cairn_storage_flush(r);
}

void cairn_transfer(struct cairn_replica *r, uint32_t server)
{
    if (!r->stopped && r->role == LEADER && r->hands_to == NOBODY && server < SERVERS &&
        is_peer(r, server) && r->changes_to == 0) {
        r->hands_to = server;
        r->hands_until = r->now + r->config.election_timeout;
    }
}
