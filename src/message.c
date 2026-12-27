/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

static void fill_in(const struct cairn_replica *r, struct message *message)
{
    bool in_first_version = message->kind == ASK_VERSION || message->kind == KNOWS_VERSION;

    message->version = in_first_version ? 1 : cairn_log_version(r, r->commit);
    message->knows = r->config.version;
    message->flags |= r->lost ? LOST : 0;
    if (message->kind != ASK_IF_ELECTED) {
        message->term = r->term;
    }
    message->incarnation = r->incarnation;
    message->taken = r->claims[r->config.server].index;
    message->taken_digest = r->claims[r->config.server].digest;
    message->agreed = r->agreed;
    message->agreed_digest = r->agreed_digest;
}

/* The packet holds the fixed parts after the message, up to `fixed`, and then other bytes. */
static void post(struct cairn_replica *r, uint32_t to, struct message *message, size_t fixed,
                 size_t size)
{
    memcpy(r->packet, message, sizeof(*message));
    message->sum = cairn_hash(1, r->packet + sizeof(message->sum), fixed - sizeof(message->sum));
    memcpy(r->packet, &message->sum, sizeof(message->sum));
    r->host.send(r->host.context, to, r->packet, size);
}

void cairn_send(struct cairn_replica *r, uint32_t to, struct message message)
{
    if (cairn_may_speak(r)) {
        fill_in(r, &message);
        post(r, to, &message, sizeof(message), sizeof(message));
    }
}

void cairn_send_to_members(struct cairn_replica *r, struct message message)
{
    for (uint32_t server = 0; server < SERVERS; server++) {
        if ((r->members >> server & 1) != 0 && server != r->config.server) {
            cairn_send(r, server, message);
        }
    }
}

uint64_t cairn_send_entries(struct cairn_replica *r, uint32_t to, struct message message,
                            uint64_t first, uint64_t last)
{
    uint64_t bytes = 0;
    uint8_t *at = r->packet + sizeof(message);
    size_t fixed;

    if (!cairn_may_speak(r)) {
        return 0;
    }
    for (uint64_t i = first; i <= last && message.count < BATCH; i++) {
        const struct entry *entry = cairn_log_at(r, i);
        struct name name = entry->name;

        if (entry->missing || bytes + name.size > 4 * r->config.command_max) {
            break;
        }
        name.offset = 0;
        memcpy(at, &name, sizeof(name));
        at += sizeof(name);
        bytes += name.size;
        message.count++;
    }
    fixed = (size_t)(at - r->packet);
    for (uint64_t i = 0; i < message.count; i++) {
        const struct entry *entry = cairn_log_at(r, first + i);

        memcpy(at, cairn_log_command(r, entry), entry->name.size);
        at += entry->name.size;
    }
    fill_in(r, &message);
    post(r, to, &message, fixed, fixed + bytes);
    return message.count;
}

void cairn_send_image(struct cairn_replica *r, uint32_t to, struct message message)
{
    const size_t fixed = sizeof(message) + sizeof(r->image);

    if (cairn_may_speak(r)) {
        memcpy(r->packet + sizeof(message), &r->image, sizeof(r->image));
        memcpy(r->packet + fixed, r->memory + r->image.offset, r->image.size);
        fill_in(r, &message);
        post(r, to, &message, fixed, fixed + r->image.size);
    }
}

static bool unpack_entries(const struct cairn_replica *r, const uint8_t *data, size_t size,
                           struct packet *packet)
{
    const struct message *m = &packet->message;
    uint64_t first = m->kind == APPEND ? m->index + 1 : m->index;
    size_t left = size - sizeof(*m) - m->count * sizeof(struct name);
    const uint8_t *command = data + size - left;

    memcpy(packet->names, data + sizeof(*m), m->count * sizeof(struct name));
    packet->bytes = command;
    for (uint64_t i = 0; i < m->count; i++) {
        const struct name *name = &packet->names[i];

        if (name->index != first + i || name->client > r->config.clients ||
            name->size > r->config.command_max || name->size > left ||
            cairn_hash(0, command, name->size) != name->sum) {
            return false;
        }
        command += name->size;
        left -= name->size;
    }
    return left == 0;
}

static bool unpack_image(const struct cairn_replica *r, const uint8_t *data, size_t size,
                         struct packet *packet)
{
    const size_t fixed = sizeof(packet->message) + sizeof(packet->image);
    const struct image *image = &packet->image;

    memcpy(&packet->image, data + sizeof(packet->message), sizeof(packet->image));
    packet->bytes = data + fixed;
    return image->size == size - fixed && image->size <= cairn_storage_image_max(&r->config) &&
           image->clients <= r->config.clients &&
           image->clients * sizeof(struct client) <= image->size &&
           cairn_hash(0, packet->bytes, image->size) == image->sum;
}

bool cairn_unpack(const struct cairn_replica *r, const void *data, size_t size,
                  struct packet *packet)
{
    struct message *m = &packet->message;
    bool has_image, has_entries;
    size_t fixed = sizeof(*m);

    if (size < sizeof(*m)) {
        return false;
    }
    memcpy(m, data, sizeof(*m));
    has_entries = m->kind == APPEND || m->kind == GIVE_ENTRIES;
    has_image = m->kind == INSTALL || m->kind == GIVE_IMAGE;
    if (m->count > (has_entries ? BATCH : 0)) {
        return false;
    }
    fixed += m->count * sizeof(struct name) + (has_image ? sizeof(struct image) : 0);
    if (size < fixed ||
        cairn_hash(1, (const uint8_t *)data + sizeof(m->sum), fixed - sizeof(m->sum)) != m->sum) {
        return false;
    }
    return has_image     ? unpack_image(r, data, size, packet)
           : has_entries ? unpack_entries(r, data, size, packet)
                         : size == fixed;
}
