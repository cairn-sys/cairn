/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_SIM_DISK_H
#define CAIRN_SIM_DISK_H

#include "random.h"

#include <stddef.h>

/* A file on a disk behind a page cache.
 *
 * Writes go to the cache. They reach the disk when a sync covers them, when
 * the cache is full, or by chance when the power fails. */
struct disk;

struct disk *cairn_sim_disk_new(size_t size, struct random *random);
void cairn_sim_disk_free(struct disk *disk);

/* Returns false if the range is outside the disk. */
bool cairn_sim_disk_write(struct disk *disk, uint64_t offset, const void *data, size_t size);
void cairn_sim_disk_read(const struct disk *disk, uint64_t offset, void *data, size_t size);

/* Number of writes so far. A sync covers all writes up to its number. */
uint64_t cairn_sim_disk_writes(const struct disk *disk);

/* Number of writes that no sync has covered yet. */
size_t cairn_sim_disk_unsynced(const struct disk *disk);

/* Number of bytes written so far. */
uint64_t cairn_sim_disk_written(const struct disk *disk);

/* A failed sync drops the writes it covered but leaves them in the cache, and
 * the next sync does not mention it. Linux file systems do this. */
void cairn_sim_disk_sync(struct disk *disk, uint64_t writes, bool succeeds);

/* Any aligned 8-byte unit of an unsynced write may or may not survive. */
void cairn_sim_disk_lose_power(struct disk *disk);

/* Remembers the contents, so that disk_damage can bring them back. */
void cairn_sim_disk_remember(struct disk *disk);

/* Changes one stretch of at most max bytes. Returns false if there is nothing
 * to damage, or if unsynced writes are pending. */
bool cairn_sim_disk_damage(struct disk *disk, size_t max);

/* Replaces these bytes wherever the disk holds them, and returns how often. */
unsigned cairn_sim_disk_exchange(struct disk *disk, const void *old, const void *new, size_t size);

/* Inverts these bytes, as far as the disk was ever used. */
void cairn_sim_disk_invert(struct disk *disk, uint64_t offset, size_t size, uint8_t bits);

/* The end of the part that was ever written. */
size_t cairn_sim_disk_used(const struct disk *disk);

/* The first byte from here on that is not zero, going round at the end. */
uint64_t cairn_sim_disk_next_byte(const struct disk *disk, uint64_t offset);

/* Puts an empty disk in its place. */
void cairn_sim_disk_replace(struct disk *disk);

/* Marks the writes that become stable in between. */
void cairn_sim_disk_start_marking(struct disk *disk);
void cairn_sim_disk_stop_marking(struct disk *disk);

size_t cairn_sim_disk_marked(const struct disk *disk);

/* Damages a marked write, counted from the last one. Returns false if there is
 * no such write. */
bool cairn_sim_disk_damage_write(struct disk *disk, unsigned which);

#endif
