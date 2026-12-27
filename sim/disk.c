/* SPDX-License-Identifier: Apache-2.0 */
#include "disk.h"

#include <stdlib.h>
#include <string.h>

enum { MAX_PENDING = 4096, MAX_MARKED = 256, UNIT = 8 };

struct write {
    uint64_t offset;
    size_t size;
    uint8_t *data;
};

struct disk {
    struct random *random;
    size_t size;
    size_t used;
    uint8_t *stable;
    uint8_t *cache;
    uint8_t *old;
    struct write pending[MAX_PENDING];
    size_t pending_count;
    uint64_t writes;
    uint64_t written; /* bytes */
    bool marking;
    struct write marked[MAX_MARKED]; /* without data */
    size_t marked_count;
};

struct disk *cairn_sim_disk_new(size_t size, struct random *random)
{
    struct disk *disk = calloc(1, sizeof(*disk));

    if (disk == NULL) {
        abort();
    }
    disk->random = random;
    disk->size = size;
    disk->stable = calloc(1, size);
    disk->cache = calloc(1, size);
    disk->old = calloc(1, size);
    if (disk->stable == NULL || disk->cache == NULL || disk->old == NULL) {
        abort();
    }
    return disk;
}

/* Removes the oldest pending writes, after storing them if asked to. */
static void retire(struct disk *disk, size_t count, bool store)
{
    for (size_t i = 0; i < count; i++) {
        struct write *write = &disk->pending[i];

        if (store) {
            memcpy(disk->stable + write->offset, write->data, write->size);
            if (disk->marking && disk->marked_count < MAX_MARKED) {
                disk->marked[disk->marked_count++] =
                    (struct write){write->offset, write->size, NULL};
            }
        }
        free(write->data);
    }
    disk->pending_count -= count;
    memmove(disk->pending, disk->pending + count, disk->pending_count * sizeof(disk->pending[0]));
}

void cairn_sim_disk_free(struct disk *disk)
{
    if (disk == NULL) {
        return;
    }
    retire(disk, disk->pending_count, false);
    free(disk->stable);
    free(disk->cache);
    free(disk->old);
    free(disk);
}

bool cairn_sim_disk_write(struct disk *disk, uint64_t offset, const void *data, size_t size)
{
    struct write *write;

    if (offset > disk->size || size > disk->size - offset) {
        return false;
    }
    if (size == 0) {
        return true;
    }
    if (disk->pending_count == MAX_PENDING) {
        retire(disk, MAX_PENDING / 2, true);
    }
    write = &disk->pending[disk->pending_count++];
    write->offset = offset;
    write->size = size;
    write->data = malloc(size);
    if (write->data == NULL) {
        abort();
    }
    memcpy(write->data, data, size);
    memcpy(disk->cache + offset, data, size);
    if (disk->used < offset + size) {
        disk->used = offset + size;
    }
    disk->writes++;
    disk->written += size;
    return true;
}

size_t cairn_sim_disk_unsynced(const struct disk *disk) { return disk->pending_count; }

uint64_t cairn_sim_disk_written(const struct disk *disk) { return disk->written; }

void cairn_sim_disk_read(const struct disk *disk, uint64_t offset, void *data, size_t size)
{
    size_t available = offset < disk->size ? disk->size - offset : 0;

    if (available > size) {
        available = size;
    }
    memset(data, 0, size);
    if (available > 0) {
        memcpy(data, disk->cache + offset, available);
    }
}

uint64_t cairn_sim_disk_writes(const struct disk *disk) { return disk->writes; }

void cairn_sim_disk_sync(struct disk *disk, uint64_t writes, bool succeeds)
{
    uint64_t retired = disk->writes - disk->pending_count;

    if (writes > retired) {
        retire(disk, writes - retired, succeeds);
    }
}

void cairn_sim_disk_lose_power(struct disk *disk)
{
    enum { NOTHING, SOME_UNITS, SOME_WRITES, OLDEST_WRITES, ALL_BUT_ONE, EVERYTHING, OUTCOMES };
    uint64_t outcome = random_below(disk->random, OUTCOMES);
    size_t oldest = random_below(disk->random, disk->pending_count + 1);

    for (size_t i = 0; i < disk->pending_count; i++) {
        const struct write *write = &disk->pending[i];
        bool survives = outcome == EVERYTHING || (outcome == OLDEST_WRITES && i < oldest) ||
                        (outcome == ALL_BUT_ONE && i != oldest) ||
                        (outcome == SOME_WRITES && random_one_in(disk->random, 2));
        size_t done = 0;

        while (done < write->size) {
            size_t unit = UNIT - (write->offset + done) % UNIT;

            if (unit > write->size - done) {
                unit = write->size - done;
            }
            if (survives || (outcome == SOME_UNITS && random_one_in(disk->random, 2))) {
                memcpy(disk->stable + write->offset + done, write->data + done, unit);
            }
            done += unit;
        }
    }
    retire(disk, disk->pending_count, false);
    memcpy(disk->cache, disk->stable, disk->used);
}

void cairn_sim_disk_remember(struct disk *disk) { memcpy(disk->old, disk->stable, disk->used); }

bool cairn_sim_disk_damage(struct disk *disk, size_t max)
{
    enum { ONE_BIT, ZEROS, NOISE, OLD_DATA, KINDS };
    uint64_t kind = random_below(disk->random, KINDS);
    size_t start;
    size_t size;

    if (disk->pending_count > 0 || disk->used == 0) {
        return false;
    }
    start = random_below(disk->random, disk->used);
    size = 1 + random_below(disk->random, random_one_in(disk->random, 2) ? 64 : max);
    if (size > disk->used - start) {
        size = disk->used - start;
    }
    switch (kind) {
    case ONE_BIT:
        disk->stable[start] ^= (uint8_t)(1u << random_below(disk->random, 8));
        break;
    case ZEROS:
        memset(disk->stable + start, 0, size);
        break;
    case NOISE:
        for (size_t i = 0; i < size; i++) {
            disk->stable[start + i] = (uint8_t)random_next(disk->random);
        }
        break;
    default:
        memcpy(disk->stable + start, disk->old + start, size);
        break;
    }
    memcpy(disk->cache + start, disk->stable + start, size);
    return true;
}

void cairn_sim_disk_invert(struct disk *disk, uint64_t offset, size_t size, uint8_t bits)
{
    for (uint64_t i = offset; i < offset + size && i < disk->used; i++) {
        disk->stable[i] ^= bits;
        disk->cache[i] = disk->stable[i];
    }
}

size_t cairn_sim_disk_used(const struct disk *disk) { return disk->used; }

uint64_t cairn_sim_disk_next_byte(const struct disk *disk, uint64_t offset)
{
    for (size_t i = 0; i < disk->used; i++) {
        if (disk->stable[(offset + i) % disk->used] != 0) {
            return (offset + i) % disk->used;
        }
    }
    return 0;
}

void cairn_sim_disk_replace(struct disk *disk)
{
    retire(disk, disk->pending_count, false);
    memset(disk->stable, 0, disk->used);
    memset(disk->cache, 0, disk->used);
    memset(disk->old, 0, disk->used);
}

unsigned cairn_sim_disk_exchange(struct disk *disk, const void *old, const void *new, size_t size)
{
    unsigned count = 0;

    for (size_t at = 0; at + size <= disk->size; at++) {
        if (memcmp(disk->stable + at, old, size) == 0) {
            memcpy(disk->stable + at, new, size);
            memcpy(disk->cache + at, new, size);
            count++;
        }
    }
    return count;
}

void cairn_sim_disk_start_marking(struct disk *disk)
{
    disk->marking = true;
    disk->marked_count = 0;
}

void cairn_sim_disk_stop_marking(struct disk *disk) { disk->marking = false; }

size_t cairn_sim_disk_marked(const struct disk *disk) { return disk->marked_count; }

bool cairn_sim_disk_damage_write(struct disk *disk, unsigned which)
{
    const struct write *write;
    size_t at;

    if (which >= disk->marked_count || disk->pending_count > 0) {
        return false;
    }
    write = &disk->marked[disk->marked_count - 1 - which];
    at = write->offset + write->size / 2;
    disk->stable[at] ^= 1;
    disk->cache[at] = disk->stable[at];
    return true;
}
