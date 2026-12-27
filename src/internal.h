/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_INTERNAL_H
#define CAIRN_INTERNAL_H

#include "cairn/replica.h"

#include <stdbool.h>
#include <string.h>

/* What goes to storage and to the network consists of 64-bit numbers, lowest byte first. */
#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#error "only little-endian machines are supported"
#endif

enum { SERVERS = 32, OPEN = CAIRN_OPEN_REQUESTS };

#define NOBODY UINT32_MAX

/* ---- What is stored and sent ---- */

/* What an entry without a client changes, from its place in the log on. */
enum change { NOTHING, MEMBERS, IN_VERSION, SNAPSHOT, REPLACED /* + server */ };

/* An entry of the log without its command. Place and term identify it, and with it all entries
 * before it. Damage can make a command unreadable, but not a name: names are stored twice. */
struct name {
    uint64_t index;
    uint64_t term;
    uint64_t client;     /* 0 if the leader itself wrote the entry */
    uint64_t request;    /* or what changes */
    uint64_t first_open; /* or its new value */
    uint64_t size;
    uint64_t sum;    /* of the command */
    uint64_t offset; /* of the command in the storage of this server */
};

/* A snapshot without its bytes: what the clients were answered, then the saved state. */
struct image {
    uint64_t index;
    uint64_t term;
    uint64_t position;
    uint64_t members;
    uint64_t version;
    uint64_t clients; /* the highest number that a client had */
    uint64_t incarnations[SERVERS];
    uint64_t size;
    uint64_t sum;
    uint64_t offset;
};

struct client {
    uint64_t first_open;
    struct {
        uint64_t request;
        uint64_t position;
    } done[OPEN]; /* each request at its number modulo OPEN */
};

_Static_assert(sizeof(struct client) == CAIRN_CLIENT_SIZE, "part of every snapshot");

enum kind {
    ASK_IF_ELECTED = 1, /* term is only a proposal */
    WOULD_ELECT,
    ASK_VOTE,
    VOTE,
    APPEND, /* entries, after the one at index */
    ACKNOWLEDGE,
    INSTALL, /* a snapshot */
    TAKE_OVER,
    ASK_ENTRY,
    ASK_IMAGE,
    GIVE_ENTRIES, /* from the one at index on */
    GIVE_IMAGE,
    CANNOT_GIVE,
    ASK_VERSION, /* always in version 1, which every server knows */
    KNOWS_VERSION
};

enum flag {
    YES = 1,
    LOST = 2,        /* the sender lost its disk, and nobody has replaced it yet */
    SAME_NAME = 4,   /* the sender has the entry, but its command is bad too */
    WAS_DURABLE = 8, /* the bad copy was on disk once, a power cut did not cause it */
    IS_DECIDED = 16  /* the sender knows that the entry is committed */
};

struct message {
    uint64_t sum; /* of the fixed parts. Commands and snapshots have their own. */
    uint64_t version;
    uint64_t knows; /* the newest version that the sender knows */
    uint64_t kind;
    uint64_t flags;
    uint64_t term;
    uint64_t incarnation; /* of the sender */
    uint64_t recorded;    /* the incarnation that the leader's log has for the receiver */
    uint64_t index;
    uint64_t index_term;
    uint64_t count;
    uint64_t commit;
    uint64_t round;        /* counts the leader's questions whether it still leads */
    uint64_t taken;        /* the place of the sender's last snapshot */
    uint64_t taken_digest; /* and what it holds */
    uint64_t agreed;       /* the last one that a majority has. True for ever, in any term. */
    uint64_t agreed_digest;
};

/* One message holds at most this many entries, and commands of 4 * command_max bytes. */
enum { BATCH = 16 };

/* ---- What a replica keeps in memory ---- */

struct entry {
    struct name name;
    uint64_t change; /* the last place up to here where something changes, or 0 */
    bool missing;    /* the command is unreadable */
};

struct read {
    uint64_t client;
    uint64_t request;
    uint64_t index; /* must be applied first */
    uint64_t round; /* must be confirmed first */
};

/* What a leader knows of another server. */
struct peer {
    uint64_t next;           /* the entry to send next */
    uint64_t has;            /* the log of the server agrees up to here, durably */
    uint64_t had;            /* the same at the last heartbeat */
    bool probes;             /* next is a guess, so one message at a time */
    uint64_t counts;         /* the same as has, or 0 while the server is lost */
    uint64_t round;          /* the last question that it answered */
    uint64_t heard_at;       /* when it last answered */
    uint64_t installs_until; /* a snapshot may be on its way until then */
    uint64_t lost_as;        /* the new incarnation of a server that lost its disk, or 0 */
};

enum role { FOLLOWER, CANDIDATE, LEADER };

struct cairn_replica {
    struct cairn_config config;
    struct cairn_host host;
    bool stopped;
    uint64_t now;

    /* Term, vote and incarnation are on disk before a message mentions them. */
    uint64_t term;
    uint32_t vote;
    uint64_t incarnation; /* 0, or a number of its own since the server lost its disk */
    bool lost;            /* the disk was lost, and no committed entry says so yet */
    enum role role;
    uint32_t leader;
    uint32_t votes;
    bool asks;           /* whether it would be elected */
    uint32_t supporters; /* that said yes to this. It is no vote. */
    bool tells_vote;     /* as soon as it is on disk: to others that it stands, or to its choice */
    uint64_t deadline;   /* stands for election then */
    uint64_t leader_at;  /* when it last heard a leader, or 0 */

    /* The log. Entry i is entries[i & mask]. */
    struct image image; /* stands for the entries up to image.index */
    bool image_missing; /* its bytes are unreadable */
    struct entry *entries;
    uint64_t mask;
    uint64_t last;
    uint64_t missing; /* the first entry with an unreadable command, or 0 */
    uint64_t durable; /* up to here the log is on disk and readable */
    uint64_t proved;  /* up to here it was on disk once, as the journal says */
    uint64_t commit;
    uint64_t applied;
    uint64_t position;
    uint64_t live;    /* bytes of all commands in the log */
    uint32_t members; /* the last set in the log. It counts before it is committed. */

    /* Clients */
    struct client *clients;
    uint64_t client_count;     /* the highest number so far */
    uint64_t (*waiting)[OPEN]; /* requests to answer once they are applied */
    uint64_t (*logged)[OPEN];  /* where a request was put in the log. Only a hint. */
    struct read *reads;        /* a queue, first come, first served */
    uint64_t read_capacity, read_head, read_count;

    /* While it leads */
    struct peer peers[SERVERS];
    uint64_t round;
    uint64_t heartbeat;
    uint32_t changes_to; /* the members to use once the whole log is committed, or 0 */
    uint64_t changes_until;
    uint32_t hands_to;
    uint64_t hands_until;

    /* While it follows */
    uint64_t checked; /* the log agrees with the leader's up to here */
    uint64_t heard_round;
    bool owes_acknowledgement;

    /* Snapshots */
    struct image taken; /* its own, not agreed on yet, or index 0 */
    uint8_t *taken_bytes;
    uint64_t taken_digest;
    uint64_t agreed;
    uint64_t agreed_digest;
    struct {
        uint64_t index;
        uint64_t digest;
    } claims[SERVERS];       /* the last snapshot of each */
    uint64_t knows[SERVERS]; /* the newest version that each one knows */

    /* Repair */
    uint64_t asks_at;
    struct {
        uint64_t index, term, last_term; /* what was asked, and the end of the log then */
        bool decided;
        uint32_t absent; /* servers without the entry */
        uint32_t bad;    /* servers that cannot read it either */
        uint32_t proved; /* bad copies that were durable once, this server included */
        uint32_t gone;   /* servers that lost their disk */
    } answers;
    struct {
        uint64_t index, term;
    } asked[SERVERS]; /* questions that wait for a sync */

    /* Storage, and its copy in memory */
    uint8_t *memory;
    uint64_t names;     /* size of one copy of the journal */
    uint64_t base;      /* of the half in use */
    uint64_t names_end; /* from base */
    uint64_t bytes_end; /* from base */
    uint64_t names_written, bytes_written;
    uint64_t sum;        /* of the last record */
    uint64_t life;       /* a random number for each time the server runs */
    uint64_t generation; /* of the half in use */
    bool dirty;
    uint64_t issued;    /* the last sync that was asked for */
    uint64_t synced;    /* and the last one that succeeded */
    uint64_t noting;    /* and proved will be at least this */
    uint64_t syncing;   /* durable will be this when the sync under way succeeds */
    uint64_t valid_at;  /* the sync that makes the half in use count */
    uint64_t ballot_at; /* the sync that makes term, vote and incarnation durable */
    uint64_t repaired_at;
    uint64_t noted, noted_commit; /* what the journal says of itself */
    uint64_t notes_at;

    uint8_t *packet;
};

/* ---- hash.c ---- */

/* SipHash-1-3. */
uint64_t cairn_hash(uint64_t key, const void *data, size_t size);

/* ---- storage.c ---- */

/* What a snapshot holds at most, and the log. */
uint64_t cairn_storage_image_max(const struct cairn_config *config);
uint64_t cairn_storage_entries_max(const struct cairn_config *config);

/* Returns false if the storage holds more than the settings allow. */
bool cairn_storage_recover(struct cairn_replica *r);

/* Whether so many more entries, with so many bytes of commands, can be written down. Moves to
 * the other half of storage if that helps. Room for a few other records is always left. */
bool cairn_storage_room(struct cairn_replica *r, uint64_t entries, uint64_t bytes);

/* No more of its own or its clients' entries, so that others can still be stored. */
bool cairn_storage_is_half_full(const struct cairn_replica *r, uint64_t bytes);
bool cairn_storage_wants_snapshot(const struct cairn_replica *r);

/* Whether the other half is free. */
bool cairn_storage_can_switch(const struct cairn_replica *r);

/* Writes all that matters to the other half: the snapshot with these bytes, and the log. */
void cairn_storage_switch(struct cairn_replica *r, const uint8_t *image_bytes);

void cairn_storage_put_ballot(struct cairn_replica *r);
void cairn_storage_put_entry(struct cairn_replica *r, struct entry *entry, const void *command);
void cairn_storage_repair(struct cairn_replica *r, const struct entry *entry, const void *command);

/* The bytes that a command takes. */
uint64_t cairn_storage_pad(uint64_t size);

/* The sync that makes what is written now count. */
uint64_t cairn_storage_next(const struct cairn_replica *r);

/* Starts a sync if there is a need and none is under way. */
void cairn_storage_flush(struct cairn_replica *r);
void cairn_storage_synced(struct cairn_replica *r, uint64_t ticket);

/* How far this server may say that it has the log. */
uint64_t cairn_storage_confirmed(const struct cairn_replica *r);

/* A torn entry and one that went bad later look the same, unless a later record says that the
 * entry was durable. So a server that has nothing else to write writes such a record. */
void cairn_storage_note_durable(struct cairn_replica *r);

/* ---- log.c ---- */

struct entry *cairn_log_at(const struct cairn_replica *r, uint64_t index);
uint64_t cairn_log_term(const struct cairn_replica *r, uint64_t index);
bool cairn_log_has(const struct cairn_replica *r, uint64_t index, uint64_t term);
const uint8_t *cairn_log_command(const struct cairn_replica *r, const struct entry *entry);

/* The last place up to index with this change, or 0 if that is in the snapshot. */
uint64_t cairn_log_find(const struct cairn_replica *r, uint64_t index, uint64_t change);

/* What is in force right after an entry. */
uint32_t cairn_log_members(const struct cairn_replica *r, uint64_t index);
uint64_t cairn_log_version(const struct cairn_replica *r, uint64_t index);
uint64_t cairn_log_incarnation(const struct cairn_replica *r, uint64_t index, uint32_t server);

bool cairn_log_is_whole(const struct cairn_replica *r);

/* Puts an entry at its place. What stood there and after it is gone. cairn_log_set does so
 * only in memory. */
struct entry *cairn_log_set(struct cairn_replica *r, const struct name *name);
void cairn_log_put(struct cairn_replica *r, const struct name *name, const void *command);

/* The leader adds one of its own. There must be room. */
void cairn_log_add_change(struct cairn_replica *r, uint64_t change, uint64_t value);
void cairn_log_repair(struct cairn_replica *r, const struct name *name, const void *command);
void cairn_log_drop(struct cairn_replica *r, uint64_t from);

/* Lets a snapshot stand for the entries up to it. Keeps what follows if it fits. */
void cairn_log_replace(struct cairn_replica *r, const struct image *image);
void cairn_log_apply(struct cairn_replica *r);

/* ---- message.c ---- */

struct packet {
    struct message message;
    struct name names[BATCH];
    struct image image;
    const uint8_t *bytes; /* of the commands or the snapshot */
};

/* These send nothing while the term, vote or incarnation is not on disk yet. */
void cairn_send(struct cairn_replica *r, uint32_t to, struct message message);
uint64_t cairn_send_entries(struct cairn_replica *r, uint32_t to, struct message message,
                            uint64_t first, uint64_t last); /* returns how many */
void cairn_send_image(struct cairn_replica *r, uint32_t to, struct message message);
void cairn_send_to_members(struct cairn_replica *r, struct message message);
bool cairn_unpack(const struct cairn_replica *r, const void *data, size_t size,
                  struct packet *packet);

/* ---- election.c ---- */

bool cairn_is_majority(uint32_t servers, uint32_t members);
uint32_t cairn_self(const struct cairn_replica *r);

/* Whether what this server says of itself is durable. */
bool cairn_may_speak(const struct cairn_replica *r);

/* Stops, because it cannot go on safely. */
void cairn_stop(struct cairn_replica *r);
void cairn_reset_deadline(struct cairn_replica *r);

/* Follows whoever leads this term, or a newer one. */
void cairn_follow(struct cairn_replica *r, uint64_t term);
void cairn_try_to_stand(struct cairn_replica *r);
void cairn_election_synced(struct cairn_replica *r);
void cairn_on_ask_if_elected(struct cairn_replica *r, uint32_t from, const struct message *m);
void cairn_on_would_elect(struct cairn_replica *r, uint32_t from, const struct message *m);
void cairn_on_ask_vote(struct cairn_replica *r, uint32_t from, const struct message *m);
void cairn_on_vote(struct cairn_replica *r, uint32_t from, const struct message *m);
void cairn_on_take_over(struct cairn_replica *r, const struct message *m);

/* ---- leader.c ---- */

void cairn_lead(struct cairn_replica *r);
void cairn_stop_leading(struct cairn_replica *r);
void cairn_lead_on(struct cairn_replica *r);
void cairn_leader_synced(struct cairn_replica *r);
void cairn_on_acknowledge(struct cairn_replica *r, uint32_t from, const struct message *m,
                          bool counts);

/* ---- follower.c ---- */

void cairn_on_append(struct cairn_replica *r, uint32_t from, const struct packet *packet);
void cairn_on_install(struct cairn_replica *r, uint32_t from, const struct packet *packet);
void cairn_follower_synced(struct cairn_replica *r);

/* ---- repair.c ---- */

void cairn_ask_for_repair(struct cairn_replica *r);
void cairn_on_ask(struct cairn_replica *r, uint32_t from, const struct message *m);
void cairn_repair_synced(struct cairn_replica *r);
void cairn_on_give_entries(struct cairn_replica *r, const struct packet *packet);
void cairn_on_cannot_give(struct cairn_replica *r, uint32_t from, const struct message *m);

/* ---- snapshot.c ---- */

void cairn_take_snapshot(struct cairn_replica *r);

/* Uses its own snapshot if a majority has the same, and stops if a majority has another. */
void cairn_compare_snapshots(struct cairn_replica *r);
void cairn_hear_snapshots(struct cairn_replica *r, uint32_t from, const struct message *m);
void cairn_ask_for_snapshot(struct cairn_replica *r);

/* Takes over a snapshot from another server, if it helps. Returns false if it has to wait. */
bool cairn_install(struct cairn_replica *r, const struct image *image, const uint8_t *bytes);
void cairn_load(struct cairn_replica *r, const uint8_t *bytes);
uint64_t cairn_digest(const struct image *image);

#endif
