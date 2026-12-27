/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

struct entry *cairn_log_at(const struct cairn_replica *r, uint64_t index)
{
    return &r->entries[index & r->mask];
}

uint64_t cairn_log_term(const struct cairn_replica *r, uint64_t index)
{
    return index == r->image.index ? r->image.term : cairn_log_at(r, index)->name.term;
}

bool cairn_log_has(const struct cairn_replica *r, uint64_t index, uint64_t term)
{
    return index >= r->image.index && index <= r->last && cairn_log_term(r, index) == term;
}

const uint8_t *cairn_log_command(const struct cairn_replica *r, const struct entry *entry)
{
    return r->memory + entry->name.offset;
}

/* The last change up to an entry that is in the log, or 0. */
static uint64_t last_change(const struct cairn_replica *r, uint64_t index)
{
    uint64_t change = index > r->image.index ? cairn_log_at(r, index)->change : 0;

    return change > r->image.index ? change : 0;
}

uint64_t cairn_log_find(const struct cairn_replica *r, uint64_t index, uint64_t change)
{
    uint64_t i = last_change(r, index < r->last ? index : r->last);

    while (i > 0 && cairn_log_at(r, i)->name.request != change) {
        i = last_change(r, i - 1);
    }
    return i;
}

static uint64_t in_force(const struct cairn_replica *r, uint64_t index, uint64_t change,
                         uint64_t in_image)
{
    uint64_t i = cairn_log_find(r, index, change);

    return i > 0 ? cairn_log_at(r, i)->name.first_open : in_image;
}

uint32_t cairn_log_members(const struct cairn_replica *r, uint64_t index)
{
    return (uint32_t)in_force(r, index, MEMBERS, r->image.members);
}

uint64_t cairn_log_version(const struct cairn_replica *r, uint64_t index)
{
    return in_force(r, index, IN_VERSION, r->image.version);
}

uint64_t cairn_log_incarnation(const struct cairn_replica *r, uint64_t index, uint32_t server)
{
    return in_force(r, index, REPLACED + server, r->image.incarnations[server]);
}

bool cairn_log_is_whole(const struct cairn_replica *r)
{
    return !r->image_missing && r->missing == 0;
}

/* The first unreadable entry was repaired or is gone: goes on to the next one. */
static void find_missing(struct cairn_replica *r)
{
    uint64_t i = r->missing > r->image.index ? r->missing : r->image.index + 1;

    if (r->missing == 0) {
        return;
    }
    while (i <= r->last && !cairn_log_at(r, i)->missing) {
        i++;
    }
    r->missing = i <= r->last ? i : 0;
}

void cairn_log_drop(struct cairn_replica *r, uint64_t from)
{
    for (; r->last >= from; r->last--) {
        r->live -= cairn_storage_pad(cairn_log_at(r, r->last)->name.size);
    }
    /* None of these may speak of what comes here next. */
    r->durable = r->durable < r->last ? r->durable : r->last;
    r->proved = r->proved < r->last ? r->proved : r->last;
    r->syncing = r->syncing < r->last ? r->syncing : r->last;
    r->noting = r->noting < r->last ? r->noting : r->last;
    r->checked = r->checked < r->last ? r->checked : r->last;
    r->missing = r->missing <= r->last ? r->missing : 0;
    r->members = cairn_log_members(r, r->last);
}

struct entry *cairn_log_set(struct cairn_replica *r, const struct name *name)
{
    struct entry *entry = cairn_log_at(r, name->index);
    bool changes = name->client == 0 && name->request != NOTHING;

    cairn_log_drop(r, name->index);
    entry->change = changes ? name->index : last_change(r, r->last);
    entry->name = *name;
    entry->missing = false;
    r->last = name->index;
    r->live += cairn_storage_pad(name->size);
    if (changes && name->request == MEMBERS) {
        r->members = (uint32_t)name->first_open;
    }
    return entry;
}

void cairn_log_put(struct cairn_replica *r, const struct name *name, const void *command)
{
    cairn_storage_put_entry(r, cairn_log_set(r, name), command);
    if (name->client > 0) {
        r->logged[name->client - 1][name->request % OPEN] = name->index;
    }
}

void cairn_log_add_change(struct cairn_replica *r, uint64_t change, uint64_t value)
{
    const struct name name = {.index = r->last + 1,
                              .term = r->term,
                              .request = change,
                              .first_open = value,
                              .sum = cairn_hash(0, "", 0)};

    cairn_log_put(r, &name, "");
}

void cairn_log_repair(struct cairn_replica *r, const struct name *name, const void *command)
{
    struct entry *entry = cairn_log_at(r, name->index);

    /* The same place and term mean the same command, whoever sends it. */
    if (name->index <= r->image.index || !cairn_log_has(r, name->index, name->term) ||
        !entry->missing || name->size != entry->name.size || name->sum != entry->name.sum) {
        return;
    }
    cairn_storage_repair(r, entry, command);
    entry->missing = false;
    find_missing(r);
}

void cairn_log_replace(struct cairn_replica *r, const struct image *image)
{
    if (cairn_log_has(r, image->index, image->term)) {
        for (uint64_t i = r->image.index + 1; i <= image->index; i++) {
            r->live -= cairn_storage_pad(cairn_log_at(r, i)->name.size);
        }
    } else {
        cairn_log_drop(r, r->image.index + 1);
        r->last = image->index;
    }
    r->image = *image;
    r->image_missing = false;
    r->commit = r->commit > image->index ? r->commit : image->index;
    r->members = cairn_log_members(r, r->last);
    find_missing(r);
}

/* Applying a request again changes nothing, so a client may repeat it. */
static void apply(struct cairn_replica *r, const struct entry *entry)
{
    const struct name *name = &entry->name;
    struct client *client = &r->clients[name->client - 1];
    uint64_t slot = name->request % OPEN;
    uint64_t *waiting = &r->waiting[name->client - 1][slot];

    if (name->client > r->client_count) {
        r->client_count = name->client;
    }
    if (name->first_open > client->first_open) {
        client->first_open = name->first_open;
    }
    if (name->request >= client->first_open && client->done[slot].request != name->request) {
        client->done[slot].request = name->request;
        client->done[slot].position = ++r->position;
        r->host.apply(r->host.context, r->position, name->client, name->request,
                      cairn_log_command(r, entry), name->size);
    }
    if (*waiting == name->request) {
        *waiting = 0;
        if (client->done[slot].request == name->request) {
            r->host.answer(r->host.context, name->client, name->request, CAIRN_DONE,
                           client->done[slot].position);
        }
    }
}

void cairn_log_apply(struct cairn_replica *r)
{
    while (r->applied < r->commit && !r->image_missing && !r->stopped) {
        const struct entry *entry = cairn_log_at(r, r->applied + 1);

        if (entry->missing) {
            return;
        }
        r->applied++;
        if (entry->name.client > 0) {
            apply(r, entry);
        } else if (entry->name.request == SNAPSHOT) {
            cairn_take_snapshot(r);
        }
    }
}
