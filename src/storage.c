/* SPDX-License-Identifier: Apache-2.0 */
#include "internal.h"

/* Storage has two halves, and one of them is in use. A half begins with two copies of a journal
 * of names. Then come a snapshot and the commands. When a half is full, or a new snapshot makes
 * most of it useless, all that still matters is written to the other half. That half counts only
 * from its READY record on, which is written once a sync has put all of it on disk. So there is
 * always a whole half, and a snapshot is never half written.
 *
 * The copies of the journal lie further apart than a stretch of damage and a record together.
 * So every record is whole in one of them. The memory holds the same bytes as the storage. */

enum record_kind { START = 1, BALLOT, IMAGE, ENTRY, READY };

/* Each sum includes the one before, so nothing after a torn record is taken for good. */
struct record {
    uint64_t sum;
    uint64_t kind;
    uint64_t life;      /* tells this record from an older one at the same place */
    uint64_t known;     /* entries up to here have been durable */
    uint64_t committed; /* as far as the server knew */
};

struct ballot {
    uint64_t term;
    uint64_t vote;
    uint64_t incarnation;
    uint64_t lost;
};

enum {
    ENTRY_RECORD = sizeof(struct record) + sizeof(struct name),
    NAMES_MIN = CAIRN_DAMAGE + 1024,
    SPARE = 512, /* for what an event may write besides entries */
    FIRST_RECORDS =
        3 * sizeof(struct record) + sizeof(uint64_t) + sizeof(struct ballot) + sizeof(struct image)
};

_Static_assert(sizeof(struct record) + sizeof(struct image) <= NAMES_MIN - CAIRN_DAMAGE,
               "damage must not reach both copies of a record");

uint64_t cairn_storage_pad(uint64_t size) { return (size + 7) & ~(uint64_t)7; }

static uint64_t half_size(const struct cairn_config *config)
{
    return config->storage / 2 & ~(uint64_t)7;
}

/* This depends on nothing but the size of the storage, so that the limits may change. */
static uint64_t names_size(const struct cairn_config *config)
{
    return NAMES_MIN + (half_size(config) / 8 & ~(uint64_t)7);
}

uint64_t cairn_storage_image_max(const struct cairn_config *config)
{
    return cairn_storage_pad(config->state_max) + sizeof(struct client) * (uint64_t)config->clients;
}

uint64_t cairn_storage_entries_max(const struct cairn_config *config)
{
    return names_size(config) / ENTRY_RECORD;
}

static uint64_t commands_max(const struct cairn_replica *r)
{
    return half_size(&r->config) - 2 * r->names - cairn_storage_image_max(&r->config);
}

static uint64_t live_names(const struct cairn_replica *r)
{
    return FIRST_RECORDS + (r->last - r->image.index) * ENTRY_RECORD;
}

/* ---- Writing ---- */

uint64_t cairn_storage_next(const struct cairn_replica *r)
{
    return r->issued + 1 > r->valid_at ? r->issued + 1 : r->valid_at;
}

static uint64_t record_sum(uint64_t before, const uint8_t *record, size_t size)
{
    return cairn_hash(before, record + sizeof(uint64_t), size - sizeof(uint64_t));
}

static void put(struct cairn_replica *r, enum record_kind kind, const void *data, size_t size)
{
    struct record record = {.kind = kind,
                            .life = r->life,
                            .known = r->durable > r->proved ? r->durable : r->proved,
                            .committed = r->commit};
    uint8_t *at = r->memory + r->base + r->names_end;

    if (r->names_end + sizeof(record) + size > r->names) {
        cairn_stop(r); /* cairn_storage_room prevents this */
        return;
    }
    memcpy(at, &record, sizeof(record));
    memcpy(at + sizeof(record), data, size);
    r->sum = record_sum(r->sum, at, sizeof(record) + size);
    memcpy(at, &r->sum, sizeof(r->sum));
    r->names_end += sizeof(record) + size;
    r->noted = r->durable;
    r->noted_commit = r->commit;
    r->dirty = true;
}

static void put_ballot(struct cairn_replica *r)
{
    const struct ballot ballot = {
        .term = r->term, .vote = r->vote, .incarnation = r->incarnation, .lost = r->lost};

    put(r, BALLOT, &ballot, sizeof(ballot));
}

void cairn_storage_put_ballot(struct cairn_replica *r)
{
    put_ballot(r);
    r->ballot_at = cairn_storage_next(r);
}

void cairn_storage_put_entry(struct cairn_replica *r, struct entry *entry, const void *command)
{
    entry->name.offset = r->base + r->bytes_end;
    if (entry->name.size > 0) {
        memcpy(r->memory + entry->name.offset, command, entry->name.size);
    }
    r->bytes_end += cairn_storage_pad(entry->name.size);
    put(r, ENTRY, &entry->name, sizeof(entry->name));
}

void cairn_storage_repair(struct cairn_replica *r, const struct entry *entry, const void *command)
{
    uint8_t *at = r->memory + entry->name.offset;

    memcpy(at, command, entry->name.size);
    if (entry->name.offset < r->base + r->bytes_written) {
        r->host.write(r->host.context, entry->name.offset, at, entry->name.size);
    }
    r->dirty = true;
}

static void begin_half(struct cairn_replica *r, uint64_t base)
{
    r->base = base;
    r->generation++;
    r->sum = 0;
    r->names_end = r->names_written = 0;
    r->bytes_written = 2 * r->names;
    r->bytes_end = r->bytes_written + cairn_storage_pad(r->image.size);
    r->image.offset = base + r->bytes_written;
    put(r, START, &r->generation, sizeof(r->generation));
    put_ballot(r);
    put(r, IMAGE, &r->image, sizeof(r->image));
}

bool cairn_storage_can_switch(const struct cairn_replica *r) { return r->valid_at <= r->synced; }

void cairn_storage_switch(struct cairn_replica *r, const uint8_t *image_bytes)
{
    begin_half(r, r->base == 0 ? half_size(&r->config) : 0);
    if (!r->image_missing && r->image.size > 0) {
        memcpy(r->memory + r->image.offset, image_bytes, r->image.size);
    }
    for (uint64_t i = r->image.index + 1; i <= r->last; i++) {
        struct entry *entry = cairn_log_at(r, i);

        /* An unreadable command stays unreadable, whatever its bytes are. */
        cairn_storage_put_entry(r, entry, r->memory + entry->name.offset);
    }
    r->valid_at = r->issued + 2; /* one sync for all of this, and one for READY */
    if (r->ballot_at > r->issued) {
        r->ballot_at = r->valid_at;
    }
    if (r->repaired_at > r->issued) {
        r->repaired_at = r->valid_at;
    }
}

bool cairn_storage_room(struct cairn_replica *r, uint64_t entries, uint64_t bytes)
{
    uint64_t names = entries * ENTRY_RECORD + SPARE;

    if (r->names_end + names <= r->names && r->bytes_end + bytes <= half_size(&r->config)) {
        return true;
    }
    if (!cairn_storage_can_switch(r) || live_names(r) + names > r->names ||
        r->live + bytes > commands_max(r)) {
        return false;
    }
    cairn_storage_switch(r, r->memory + r->image.offset);
    return true;
}

bool cairn_storage_is_half_full(const struct cairn_replica *r, uint64_t bytes)
{
    return 2 * (live_names(r) + ENTRY_RECORD) > r->names || 2 * (r->live + bytes) > commands_max(r);
}

bool cairn_storage_wants_snapshot(const struct cairn_replica *r)
{
    return 4 * live_names(r) > r->names || 4 * r->live > commands_max(r);
}

static void write_out(struct cairn_replica *r, uint64_t copy, uint64_t from, uint64_t to)
{
    if (to > from) {
        r->host.write(r->host.context, r->base + copy + from, r->memory + r->base + from,
                      to - from);
    }
}

void cairn_storage_flush(struct cairn_replica *r)
{
    if (!r->dirty || r->issued != r->synced || r->stopped) {
        return;
    }
    write_out(r, 0, r->names_written, r->names_end);
    write_out(r, r->names, r->names_written, r->names_end);
    write_out(r, 0, r->bytes_written, r->bytes_end);
    r->names_written = r->names_end;
    r->bytes_written = r->bytes_end;
    r->noting = r->noted;
    r->syncing = r->image_missing ? 0 : r->missing > 0 ? r->missing - 1 : r->last;
    r->dirty = false;
    r->host.sync(r->host.context, ++r->issued);
}

void cairn_storage_synced(struct cairn_replica *r, uint64_t ticket)
{
    r->synced = ticket;
    if (ticket + 1 == r->valid_at) {
        put(r, READY, &r->generation, sizeof(r->generation));
        return;
    }
    r->durable = r->syncing > r->durable ? r->syncing : r->durable;
    r->proved = r->noting > r->proved ? r->noting : r->proved;
    if (r->members == cairn_self(r) && !r->dirty && r->proved < r->durable &&
        cairn_storage_room(r, 0, 0)) {
        put_ballot(r);
    }
}

/* If the only copy of an entry goes bad, nobody can say whether it was ever good. So a server
 * without others first makes its journal say so. */
uint64_t cairn_storage_confirmed(const struct cairn_replica *r)
{
    return r->members == cairn_self(r) && r->proved < r->durable ? r->proved : r->durable;
}

void cairn_storage_note_durable(struct cairn_replica *r)
{
    if (r->dirty || r->issued != r->synced ||
        (r->noted >= r->durable && r->noted_commit >= r->commit)) {
        r->notes_at = r->now + r->config.heartbeat_interval;
    } else if (r->now >= r->notes_at && cairn_storage_room(r, 0, 0)) {
        put_ballot(r);
    }
}

/* ---- Reading ---- */

static size_t content_size(uint64_t kind)
{
    switch (kind) {
    case START:
    case READY:
        return sizeof(uint64_t);
    case BALLOT:
        return sizeof(struct ballot);
    case IMAGE:
        return sizeof(struct image);
    case ENTRY:
        return sizeof(struct name);
    default:
        return 0;
    }
}

/* Returns the size of a good record at this place, or 0. */
static size_t good_record(const struct cairn_replica *r, const uint8_t *journal, uint64_t at,
                          uint64_t before)
{
    struct record record;
    size_t size;

    if (at + sizeof(record) > r->names) {
        return 0;
    }
    memcpy(&record, journal + at, sizeof(record));
    size = content_size(record.kind);
    if (size == 0 || at + sizeof(record) + size > r->names || (at == 0) != (record.kind == START) ||
        record_sum(before, journal + at, sizeof(record) + size) != record.sum) {
        return 0;
    }
    return sizeof(record) + size;
}

/* Reads both copies of a journal and mends the first one from the second. Sets where the good
 * part ends. Returns the generation of the half, or 0 if the half does not count. */
static uint64_t read_names(struct cairn_replica *r, uint64_t base, uint64_t *end)
{
    uint8_t *copy[2] = {r->memory + base, r->memory + base + r->names};
    uint64_t starts[2] = {0, 0}, generation = 0, sum = 0;
    unsigned use;

    for (unsigned i = 0; i < 2; i++) {
        r->host.read(r->host.context, base + i * r->names, copy[i], r->names);
        if (good_record(r, copy[i], 0, 0) > 0) {
            memcpy(&starts[i], copy[i] + sizeof(struct record), sizeof(starts[i]));
        }
    }
    use = starts[1] > starts[0]; /* damage may bring back an older one */
    for (*end = 0;;) {
        struct record record;
        size_t size = good_record(r, copy[use], *end, sum);

        if (size == 0 && *end > 0) {
            use = !use;
            size = good_record(r, copy[use], *end, sum);
        }
        if (size == 0) {
            return generation;
        }
        memcpy(&record, copy[use] + *end, sizeof(record));
        if (record.kind == READY) {
            memcpy(&generation, copy[use] + *end + sizeof(record), sizeof(generation));
        }
        if (use == 1) {
            memcpy(copy[0] + *end, copy[1] + *end, size);
        }
        sum = record.sum;
        *end += size;
    }
}

/* Returns false if the settings do not allow what the record holds. */
static bool replay(struct cairn_replica *r, const struct record *record, const uint8_t *content)
{
    struct ballot ballot;
    struct name name;

    switch (record->kind) {
    case BALLOT:
        memcpy(&ballot, content, sizeof(ballot));
        r->term = ballot.term;
        r->vote = (uint32_t)ballot.vote;
        r->incarnation = ballot.incarnation;
        r->lost = ballot.lost != 0;
        break;
    case IMAGE:
        memcpy(&r->image, content, sizeof(r->image));
        r->last = r->image.index;
        r->bytes_end = 2 * r->names + cairn_storage_pad(r->image.size);
        return r->image.clients <= r->config.clients &&
               r->image.size <= cairn_storage_image_max(&r->config);
    case ENTRY:
        memcpy(&name, content, sizeof(name));
        cairn_log_set(r, &name);
        r->bytes_end = name.offset - r->base + cairn_storage_pad(name.size);
        return name.client <= r->config.clients && name.size <= r->config.command_max;
    default:
        break;
    }
    return true;
}

static bool is_intact(const struct cairn_replica *r, uint64_t offset, uint64_t size, uint64_t sum)
{
    return cairn_hash(0, r->memory + offset, size) == sum;
}

/* Puts together what one half holds. Returns false if the settings do not allow it. */
static bool replay_half(struct cairn_replica *r, unsigned half, uint64_t end)
{
    r->base = half * half_size(&r->config);
    r->names_end = 0;
    r->last = r->live = r->missing = r->proved = r->commit = 0;
    while (r->names_end < end) {
        const uint8_t *at = r->memory + r->base + r->names_end;
        struct record record;
        uint64_t known;

        memcpy(&record, at, sizeof(record));
        if (!replay(r, &record, at + sizeof(record))) {
            return false;
        }
        known = record.known < r->last ? record.known : r->last;
        r->proved = known > r->proved ? known : r->proved;
        r->commit = record.committed > r->commit ? record.committed : r->commit;
        r->sum = record.sum;
        r->names_end += sizeof(record) + content_size(record.kind);
    }
    r->commit = r->commit > r->image.index ? r->commit : r->image.index;
    r->commit = r->commit < r->last ? r->commit : r->last;
    r->host.read(r->host.context, r->base + 2 * r->names, r->memory + r->base + 2 * r->names,
                 r->bytes_end - 2 * r->names);
    r->image_missing = !is_intact(r, r->image.offset, r->image.size, r->image.sum);
    for (uint64_t i = r->last; i > r->image.index; i--) {
        struct entry *entry = cairn_log_at(r, i);

        entry->missing = !is_intact(r, entry->name.offset, entry->name.size, entry->name.sum);
        r->missing = entry->missing ? i : r->missing;
    }
    return true;
}

/* A server makes its own snapshots from its log, and the other half still holds that log. So
 * if the bytes of the last one went bad, it can make them again. */
static void rebuild_image(struct cairn_replica *r, unsigned half, const uint64_t end[2])
{
    const struct image image = r->image;
    bool same = false;

    if (replay_half(r, !half, end[!half]) && !r->image_missing &&
        cairn_log_has(r, image.index, image.term)) {
        r->commit = image.index;
        cairn_load(r, r->memory + r->image.offset);
        cairn_log_apply(r);
        same = r->taken.index == image.index && r->taken.sum == image.sum;
    }
    r->taken.index = 0;
    replay_half(r, half, end[half]);
    if (same) {
        memcpy(r->memory + r->image.offset, r->taken_bytes, r->image.size);
        r->image_missing = false;
    }
}

bool cairn_storage_recover(struct cairn_replica *r)
{
    uint64_t end[2], generation[2];
    unsigned half;

    r->names = names_size(&r->config);
    r->valid_at = r->ballot_at = r->repaired_at = 1;
    for (half = 0; half < 2; half++) {
        generation[half] = read_names(r, half * half_size(&r->config), &end[half]);
    }
    half = generation[1] > generation[0];
    if (generation[half] == 0) {
        r->lost = !r->config.is_new;
        begin_half(r, 0);
        put(r, READY, &r->generation, sizeof(r->generation));
        return true;
    }
    r->generation = generation[half];
    if (!replay_half(r, half, end[half])) {
        return false;
    }
    if (r->image_missing && generation[!half] > 0) {
        rebuild_image(r, half, end);
    }
    /* All this may be in a page cache only, and after a failed sync the system may call it
     * clean. So it is written again before anybody relies on it. */
    r->bytes_written = 2 * r->names;
    r->dirty = true;
    return true;
}
