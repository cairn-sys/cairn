/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

/* Every server takes a snapshot at the same place in the log. If fewer than half of the servers
 * are wrong, a majority with equal snapshots has a right one in it, and all right ones are equal.
 * So these are right, and a server with another one is wrong. Until there is such a majority,
 * nobody knows, and all keep their logs. */

uint64_t cairn_digest(const struct image *image)
{
    return cairn_hash(2, image, offsetof(struct image, offset));
}

void cairn_take_snapshot(struct cairn_replica *r)
{
    const size_t clients = r->client_count * sizeof(struct client);
    struct image *image = &r->taken;
    size_t size;

    *image = (struct image){.index = r->applied,
                            .term = cairn_log_term(r, r->applied),
                            .position = r->position,
                            .members = cairn_log_members(r, r->applied),
                            .version = cairn_log_version(r, r->applied),
                            .clients = r->client_count};
    for (uint32_t i = 0; i < SERVERS; i++) {
        image->incarnations[i] = cairn_log_incarnation(r, r->applied, i);
    }
    memcpy(r->taken_bytes, r->clients, clients);
    size = r->host.save(r->host.context, r->taken_bytes + clients, r->config.state_max);
    if (size > r->config.state_max) {
        cairn_stop(r);
        return;
    }
    image->size = clients + size;
    image->sum = cairn_hash(0, r->taken_bytes, image->size);
    r->taken_digest = cairn_digest(image);
}

/* Lets its own snapshot stand for the log before it. */
static void use_taken(struct cairn_replica *r)
{
    const struct image image = r->taken;

    r->taken.index = 0;
    cairn_log_replace(r, &image);
    cairn_storage_switch(r, r->taken_bytes);
}

void cairn_compare_snapshots(struct cairn_replica *r)
{
    bool has_taken = r->taken.index > 0;

    r->claims[r->config.server].index = has_taken ? r->taken.index : r->image.index;
    r->claims[r->config.server].digest = has_taken ? r->taken_digest : cairn_digest(&r->image);
    for (uint32_t i = 0; i < SERVERS; i++) {
        uint32_t same = 0;

        if (r->claims[i].index <= r->agreed) {
            continue;
        }
        for (uint32_t k = 0; k < SERVERS; k++) {
            same |= (uint32_t)(r->claims[k].index == r->claims[i].index &&
                               r->claims[k].digest == r->claims[i].digest)
                    << k;
        }
        if (cairn_is_majority(same, r->members)) {
            r->agreed = r->claims[i].index;
            r->agreed_digest = r->claims[i].digest;
        }
    }
    if (!has_taken || r->agreed != r->taken.index) {
        return;
    }
    if (r->agreed_digest != r->taken_digest) {
        /* The state is wrong, the log is not. Opened again, the server starts from the last
         * snapshot that was agreed on, and applies the log to that. */
        cairn_stop(r);
    } else if (cairn_storage_can_switch(r)) {
        use_taken(r);
    }
}

void cairn_hear_snapshots(struct cairn_replica *r, uint32_t from, const struct message *m)
{
    /* Another digest for the same place: the server was wrong and has rebuilt its state. */
    if (m->taken > r->claims[from].index ||
        (m->taken == r->claims[from].index && m->taken_digest != r->claims[from].digest)) {
        r->claims[from].index = m->taken;
        r->claims[from].digest = m->taken_digest;
    } else if (m->agreed <= r->agreed) {
        return;
    }
    if (m->agreed > r->agreed) {
        r->agreed = m->agreed;
        r->agreed_digest = m->agreed_digest;
    }
    cairn_compare_snapshots(r);
}

void cairn_ask_for_snapshot(struct cairn_replica *r)
{
    if (!r->stopped && r->role == LEADER && cairn_log_find(r, r->last, SNAPSHOT) == 0 &&
        cairn_storage_room(r, 1, 0)) {
        cairn_log_add_change(r, SNAPSHOT, 0);
    }
}

void cairn_compact(struct cairn_replica *r)
{
    cairn_ask_for_snapshot(r);
    cairn_storage_flush(r);
}

void cairn_load(struct cairn_replica *r, const uint8_t *bytes)
{
    const size_t clients = r->image.clients * sizeof(struct client);

    memset(r->clients, 0, r->config.clients * sizeof(struct client));
    memcpy(r->clients, bytes, clients);
    r->client_count = r->image.clients;
    r->position = r->image.position;
    r->applied = r->image.index;
    r->host.load(r->host.context, r->position, bytes + clients, r->image.size - clients);
}

bool cairn_install(struct cairn_replica *r, const struct image *image, const uint8_t *bytes)
{
    /* A server never goes back, not even to replace a snapshot that it lost. */
    if (r->image_missing ? image->index < r->image.index : image->index <= r->applied) {
        return true;
    }
    if (!cairn_storage_can_switch(r)) {
        return false;
    }
    r->taken.index = 0;
    cairn_log_replace(r, image);
    cairn_storage_switch(r, bytes);
    cairn_load(r, bytes);
    cairn_log_apply(r);
    return true;
}
