/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_REPLICA_H
#define CAIRN_REPLICA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One server of a replicated, totally ordered log.
 *
 * A replica owns no thread, socket, file or clock. The caller passes in every
 * event and carries out every effect, so equal inputs give equal outputs.
 * Host functions must not call back into the replica.
 *
 * Disks go bad. After a restart one stretch of storage, up to CAIRN_DAMAGE
 * bytes long, may read back changed, zeroed or as it was earlier. A replica
 * repairs it from another server. It neither stops for good nor drops a
 * record that may be committed, as long as fewer than half of the disks are bad.
 * If every copy of a committed record is bad, the servers wait and answer nothing.
 * One case is beyond that: more disks go bad within about a heartbeat of the last
 * write. Then nobody can tell it from a write that a power cut interrupted.
 * An only member has nobody to ask. So it syncs twice before it confirms a record: the
 * second time to note that the record was written. It drops an unreadable one only
 * without that note, and waits otherwise.
 *
 * A server can also go wrong without noticing: memory flips a bit, or a program
 * does not do the same thing everywhere. So a snapshot replaces log entries only
 * once a majority of the members has taken the same one. A server that took
 * another one stops. When it is opened again, it rebuilds its state from the
 * last snapshot that a majority agreed on.
 *
 * Servers of two versions may run together while a cluster is upgraded. Once every member
 * has said that it knows a newer version, an entry in the log makes it the version that all
 * use. Until then any of them can go back: see cairn_look for the version in use. After that
 * a server that does not know it cannot open its storage, and is not added as a member.
 *
 * Storage never fills up. A replica writes inside the bytes it was given,
 * reuses them by itself, and declines commands before it runs out. */

enum { CAIRN_DAMAGE = 16384 };

/* The newest version of messages and storage that this library knows. Version 1 differs only in
 * its number. It is there so that upgrades can be tested from the start. */
enum { CAIRN_VERSION = 2 };

/* How many requests one client may have open at a time. */
enum { CAIRN_OPEN_REQUESTS = 16 };

/* What a server remembers of each client, in bytes. It is part of every snapshot. */
enum { CAIRN_CLIENT_SIZE = 8 + 16 * CAIRN_OPEN_REQUESTS };

/* The least storage for these limits, see cairn_config. With more, snapshots are rarer. */
#define CAIRN_STORAGE_MIN(command_max, state_max, clients)                                         \
    (((6 * (uint64_t)CAIRN_DAMAGE + 64 * (uint64_t)(command_max) + 2 * (uint64_t)(state_max) +     \
       2 * CAIRN_CLIENT_SIZE * (uint64_t)(clients)) /                                              \
          3 +                                                                                      \
      16) *                                                                                        \
     4)

/* No message is larger than this. */
#define CAIRN_MESSAGE_MAX(command_max, state_max, clients)                                         \
    (4096 + 4 * (uint64_t)(command_max) + (uint64_t)(state_max) +                                  \
     CAIRN_CLIENT_SIZE * (uint64_t)(clients))

enum cairn_status {
    CAIRN_DONE,      /* position is final */
    CAIRN_TRY_OTHER  /* this server cannot serve the request now */
};

struct cairn_config {
    uint32_t server;             /* 0 .. 31 */
    uint32_t members;            /* the first member set, one bit per server */
    uint32_t version;            /* the newest to use, 1 .. CAIRN_VERSION */
    uint64_t election_timeout;   /* in the unit of cairn_tick */
    uint64_t heartbeat_interval;

    /* The same on every server. To raise one, restart all servers before it is needed. */
    uint64_t command_max;        /* the largest command, in bytes */
    uint64_t state_max;          /* the largest state that save returns, in bytes */
    uint32_t clients;            /* their numbers are 1 .. clients */

    /* Bytes, see CAIRN_STORAGE_MIN. As much memory is used. It cannot be changed later: a
     * server with another size takes its disk for a lost one. */
    uint64_t storage;

    /* Nonzero until the first sync of a new server has succeeded. Empty storage
     * without it means that the disk was lost. Such a server has forgotten what
     * it voted for and acknowledged, so it must not take part until the others
     * have replaced it. They do that by themselves. */
    int is_new;
};

struct cairn_host {
    void *context;

    /* The network may lose, delay, repeat, reorder and damage messages. */
    void (*send)(void *context, uint32_t server, const void *message, size_t size);

    /* A write is durable only once a later sync has succeeded. After a power
     * cut, any aligned 8-byte unit of an unsynced write may be old or new.
     * Each sync is answered by cairn_synced, in the order of the calls. */
    void (*write)(void *context, uint64_t offset, const void *data, size_t size);
    void (*sync)(void *context, uint64_t ticket);
    void (*read)(void *context, uint64_t offset, void *data, size_t size);

    /* The replica cannot continue safely. The caller must close it. */
    void (*stop)(void *context);

    /* Committed commands, each once, at positions 1, 2, 3, ... */
    void (*apply)(void *context, uint64_t position, uint64_t client, uint64_t request,
                  const void *command, size_t size);

    /* Servers that applied the same commands must save the same bytes. cairn_open loads the
     * state to begin with. At position 0 that is the empty one, of size 0. A state replaces
     * all that was there before, and positions go on from it. */
    size_t (*save)(void *context, void *state, size_t capacity);
    void (*load)(void *context, uint64_t position, const void *state, size_t size);

    /* Appends answer with the command's position, reads with the log's length. */
    void (*answer)(void *context, uint64_t client, uint64_t request, enum cairn_status status,
                   uint64_t position);

    uint64_t (*random)(void *context);
};

struct cairn_replica;

/* What monitoring and tests may see from outside. */
struct cairn_view {
    uint64_t term;   /* never decreases while the replica is open */
    int leads;       /* at most one server leads a term, and leads it once */
    uint64_t damaged; /* records whose repair is not yet durable; a lost disk counts */
    uint32_t members; /* the last member set known to be committed */
    uint32_t version; /* the one in use, once that is known to be committed */

    /* A majority had the same state as this server at this position. So a caller that must
     * not give a wrong answer, even if the state of this server went wrong, can keep a sum of
     * all its answers in the state, and hold back each answer until agreed has reached the
     * position it was made at. */
    uint64_t agreed;
};

/* Recovers from storage. Unwritten storage reads as zero. Returns NULL if there
 * is no memory, or if the settings cannot work: a server above 31, no members, no
 * clients, a heartbeat interval of zero or not below the election timeout, or too
 * little storage. Also if the storage was written in a newer version. All memory
 * that a replica ever uses is allocated here. */
struct cairn_replica *cairn_open(const struct cairn_config *config, const struct cairn_host *host);
void cairn_close(struct cairn_replica *replica);
struct cairn_view cairn_look(const struct cairn_replica *replica);

void cairn_tick(struct cairn_replica *replica, uint64_t now);
void cairn_receive(struct cairn_replica *replica, uint32_t server, const void *message,
                   size_t size);
void cairn_synced(struct cairn_replica *replica, uint64_t ticket, int succeeded);

/* A command that is too large is declined by every server.
 *
 * A client numbers its requests 1, 2, 3, ... and repeats one until it is done. However
 * often it does, the command is added once, and every answer names the same position. A
 * server that cannot serve a request says so at once, so that the client can go on to
 * another one.
 *
 * first_open is the lowest number that the client has no answer to yet. All that it has open
 * lie from there up to first_open + CAIRN_OPEN_REQUESTS - 1. What is below is forgotten.
 * Requests that are open together may take effect in any order. */
void cairn_append(struct cairn_replica *replica, uint64_t client, uint64_t request,
                  uint64_t first_open, const void *command, size_t size);
void cairn_read(struct cairn_replica *replica, uint64_t client, uint64_t request);

/* Asks a leader for a snapshot. All members take it at one place in the log, and
 * it replaces the entries before that once a majority has taken the same one. Ask
 * from time to time, also when nothing is appended: this is what finds a server
 * with a wrong state. A leader also does it by itself before its storage fills up. */
void cairn_compact(struct cairn_replica *replica);

/* Asks a leader to change the members, or to hand over to another member.
 * Either may be declined. A change adds or removes one server. While one is
 * held, or leadership is being handed over, the leader declines new commands
 * and will not start the other. The change is written only once the whole log
 * is committed, so any two majorities of the old and new sets have a server in
 * common. If the election timeout passes before that write, the leader drops
 * the change and does not write it. Repeat until cairn_look shows the members. */
void cairn_change(struct cairn_replica *replica, uint32_t members);
void cairn_transfer(struct cairn_replica *replica, uint32_t server);

#ifdef __cplusplus
}
#endif
#endif
