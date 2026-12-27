/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

#include <stdlib.h>

static bool can_work(const struct cairn_config *config)
{
    /* None of these can overflow the sizes below. */
    if (config->command_max > config->storage || config->state_max > config->storage ||
        config->clients > config->storage || config->storage > SIZE_MAX / 1024) {
        return false;
    }
    return config->server < SERVERS && config->version > 0 && config->version <= CAIRN_VERSION &&
           config->members != 0 && config->clients > 0 && config->heartbeat_interval > 0 &&
           config->heartbeat_interval < config->election_timeout &&
           config->storage >=
               CAIRN_STORAGE_MIN(config->command_max, config->state_max, config->clients);
}

static bool allocate(struct cairn_replica *r)
{
    const struct cairn_config *config = &r->config;
    uint64_t capacity = 1;

    while (capacity <= cairn_storage_entries_max(config)) {
        capacity *= 2;
    }
    r->mask = capacity - 1;
    r->read_capacity = (uint64_t)config->clients * OPEN;
    r->entries = calloc(capacity, sizeof(r->entries[0]));
    r->clients = calloc(config->clients, sizeof(r->clients[0]));
    r->waiting = calloc(config->clients, sizeof(r->waiting[0]));
    r->logged = calloc(config->clients, sizeof(r->logged[0]));
    r->reads = calloc(r->read_capacity, sizeof(r->reads[0]));
    r->memory = calloc(1, config->storage);
    r->taken_bytes = calloc(1, cairn_storage_image_max(config));
    r->packet =
        calloc(1, CAIRN_MESSAGE_MAX(config->command_max, config->state_max, config->clients));
    return r->entries != NULL && r->clients != NULL && r->waiting != NULL && r->logged != NULL &&
           r->reads != NULL && r->memory != NULL && r->taken_bytes != NULL && r->packet != NULL;
}

struct cairn_replica *cairn_open(const struct cairn_config *config, const struct cairn_host *host)
{
    struct cairn_replica *r = can_work(config) ? calloc(1, sizeof(*r)) : NULL;

    if (r == NULL) {
        return NULL;
    }
    r->config = *config;
    r->host = *host;
    r->vote = r->leader = r->hands_to = NOBODY;
    r->knows[config->server] = config->version;
    r->image.members = config->members;
    r->image.version = 1;
    r->image.sum = cairn_hash(0, "", 0);
    r->life = host->random(host->context);
    if (!allocate(r) || !cairn_storage_recover(r) ||
        cairn_log_version(r, r->last) > config->version) {
        cairn_close(r);
        return NULL;
    }
    r->members = cairn_log_members(r, r->last);
    r->agreed = r->image.index;
    r->agreed_digest = cairn_digest(&r->image);
    if (!r->image_missing) {
        cairn_load(r, r->memory + r->image.offset);
        cairn_log_apply(r);
    }
    cairn_compare_snapshots(r);
    cairn_storage_flush(r);
    return r;
}

void cairn_close(struct cairn_replica *r)
{
    if (r != NULL) {
        free(r->entries);
        free(r->clients);
        free(r->waiting);
        free(r->logged);
        free(r->reads);
        free(r->memory);
        free(r->taken_bytes);
        free(r->packet);
        free(r);
    }
}

struct cairn_view cairn_look(const struct cairn_replica *r)
{
    struct cairn_view view = {.term = r->term,
                              .leads = r->role == LEADER,
                              .damaged = r->image_missing || r->lost || r->repaired_at > r->synced,
                              .members = cairn_log_members(r, r->commit),
                              .version = (uint32_t)cairn_log_version(r, r->commit),
                              .agreed = r->image.position};

    for (uint64_t i = r->missing; i > 0 && i <= r->last; i++) {
        view.damaged += cairn_log_at(r, i)->missing;
    }
    return view;
}

void cairn_tick(struct cairn_replica *r, uint64_t now)
{
    if (r->stopped) {
        return;
    }
    r->now = now > r->now ? now : r->now;
    if (r->deadline == 0) {
        cairn_reset_deadline(r);
    }
    cairn_compare_snapshots(r);
    if (r->stopped) {
        return;
    }
    if (r->role == LEADER) {
        cairn_lead_on(r);
    } else if (r->now >= r->deadline && cairn_storage_room(r, 0, 0)) {
        cairn_try_to_stand(r);
    }
    cairn_ask_for_repair(r);
    cairn_storage_note_durable(r);
    cairn_storage_flush(r);
}

static bool has_room_for(struct cairn_replica *r, const struct packet *packet)
{
    uint64_t bytes = 0;

    if (packet->message.kind != APPEND) {
        return cairn_storage_room(r, 0, 0);
    }
    for (uint64_t i = 0; i < packet->message.count; i++) {
        bytes += cairn_storage_pad(packet->names[i].size);
    }
    return cairn_storage_room(r, packet->message.count, bytes);
}

static void handle(struct cairn_replica *r, uint32_t from, const struct packet *packet)
{
    const struct message *m = &packet->message;
    /* What a server said before it lost its disk, or before its replacement is committed, is
     * no promise. */
    bool counts =
        (m->flags & LOST) == 0 && m->incarnation == cairn_log_incarnation(r, r->last, from);

    switch (m->kind) {
    case ASK_IF_ELECTED:
        cairn_on_ask_if_elected(r, from, m);
        break;
    case WOULD_ELECT:
        if (counts) {
            cairn_on_would_elect(r, from, m);
        }
        break;
    case ASK_VOTE:
        cairn_on_ask_vote(r, from, m);
        break;
    case VOTE:
        if (counts) {
            cairn_on_vote(r, from, m);
        }
        break;
    case APPEND:
        cairn_on_append(r, from, packet);
        break;
    case ACKNOWLEDGE:
        cairn_on_acknowledge(r, from, m, counts);
        break;
    case INSTALL:
        cairn_on_install(r, from, packet);
        break;
    case TAKE_OVER:
        cairn_on_take_over(r, m);
        break;
    case ASK_ENTRY:
    case ASK_IMAGE:
        cairn_on_ask(r, from, m);
        break;
    case GIVE_ENTRIES:
        cairn_on_give_entries(r, packet);
        break;
    case GIVE_IMAGE:
        cairn_install(r, &packet->image, packet->bytes);
        break;
    case CANNOT_GIVE:
        if (counts || (m->flags & LOST) != 0) {
            cairn_on_cannot_give(r, from, m);
        }
        break;
    default:
        break;
    }
}

void cairn_receive(struct cairn_replica *r, uint32_t server, const void *message, size_t size)
{
    struct packet packet;
    const struct message *m = &packet.message;
    bool was_whole;

    if (r->stopped || server >= SERVERS || server == r->config.server ||
        !cairn_unpack(r, message, size, &packet) || m->version == 0 ||
        m->version > r->config.version) {
        return;
    }
    r->knows[server] = m->knows;
    if (m->kind == ASK_VERSION || m->kind == KNOWS_VERSION) {
        if (m->kind == ASK_VERSION) {
            cairn_send(r, server, (struct message){.kind = KNOWS_VERSION});
        }
        return;
    }
    cairn_hear_snapshots(r, server, m);
    if (r->stopped || !has_room_for(r, &packet)) {
        return;
    }
    was_whole = cairn_log_is_whole(r);
    /* Whatever a server learns in a newer term, it must not use it in an older one. */
    if (m->kind != ASK_IF_ELECTED && m->term > r->term) {
        cairn_follow(r, m->term);
    }
    handle(r, server, &packet);
    if (!was_whole && cairn_log_is_whole(r) && r->dirty) {
        r->repaired_at = cairn_storage_next(r);
    }
    cairn_storage_flush(r);
}

void cairn_synced(struct cairn_replica *r, uint64_t ticket, int succeeded)
{
    if (r->stopped) {
        return;
    }
    if (!succeeded) {
        cairn_stop(r); /* nobody knows what is on disk now */
        return;
    }
    cairn_storage_synced(r, ticket);
    cairn_election_synced(r);
    if (r->role == LEADER) {
        cairn_leader_synced(r);
    } else {
        cairn_follower_synced(r);
    }
    cairn_repair_synced(r);
    cairn_storage_flush(r);
}
