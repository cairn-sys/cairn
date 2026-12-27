/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_SIM_CLUSTER_H
#define CAIRN_SIM_CLUSTER_H

#include "cairn/replica.h"
#include "cairn/sim.h"
#include "disk.h"
#include "history.h"
#include "random.h"

/* What cluster.c, which runs the cluster, shares with script.c, which steers it. */

enum { MAX_SERVERS = 5, CLIENTS = 3, MAX_COMMANDS = 240, MAX_OPERATIONS = 640, MAX_TERM = 1 << 16 };

/* More events than this under way mean that servers answer each other without
 * end. */
enum { MAX_EVENTS = 4096 };

enum { LARGE_DISK = 1 << 18, MAX_COMMAND = 4096 };

/* Durations in ticks. */
enum {
    HEARTBEAT = 8,
    ELECTION = 40,
    FAULTS_LAST = 2500,
    FAULTS_LAST_SMALL_DISK = 10000, /* fills the storage several times */
    RECOVERY = 4000,
    LEADER_SETTLES = 25 * ELECTION,
    LEADER_STAYS = 20 * ELECTION,
    NETWORK_DELAY = 5,
    SYNC_DELAY = 4
};

enum event_type { MESSAGE, SYNC_DONE, REQUEST, ANSWER };

struct event {
    uint64_t time;
    uint64_t order;
    enum event_type type;
    unsigned from;
    unsigned to;
    uint64_t life;
    uint64_t ticket;
    uint64_t writes;
    uint64_t client;
    uint64_t request;
    uint64_t first_open;
    uint64_t position;
    enum cairn_status status;
    size_t size;
    uint8_t *data;
    uint64_t sent;
    bool bad; /* changed or cut short on its way */
};

struct server {
    struct cairn_sim *cluster;
    unsigned id;
    struct cairn_replica *replica;
    struct disk *disk;
    uint64_t life;
    uint64_t clock;
    uint64_t starts_at;
    uint64_t paused_until;
    uint64_t sync_ends_at;
    uint64_t loses_power_at;
    uint64_t term;
    uint64_t leads; /* the term it leads, or 0 */
    uint64_t leads_since;
    bool clock_stopped;
    bool next_sync_fails;
    bool must_stop;
    bool slow;
    bool always_slow;
    bool damaged;
    bool lost_disk;
    bool sync_failed;
    unsigned version;        /* the newest that it knows */
    unsigned version_in_use; /* the last one that it reported */
    size_t wrong_from;       /* what it applied after this many commands is wrong */
    size_t bad_snapshot;     /* its length, if a test damaged it */
    bool wrong;              /* its state is not what its commands make */
    uint32_t members;        /* the last set it knew to be committed */
    uint64_t chosen_until;   /* it should lead by then */
    bool is_new;
    uint64_t log[MAX_COMMANDS];
    size_t length;
};

struct client {
    uint64_t request;
    size_t operation;
    size_t appends;
    uint64_t retries_at;
    uint64_t idle_until;
    unsigned server;
    bool busy;
    bool silent;   /* does not try again */
    bool deaf;     /* loses every answer that its request is done */
    bool answered; /* somehow, maybe to try another server */
};

struct cairn_sim {
    struct cairn_sim_options options;
    uint64_t seed;
    struct random random;
    FILE *output;
    uint64_t trace;
    const char *error;

    uint64_t now;
    uint64_t steps;  /* orders calls and answers within a tick */
    unsigned faults; /* active now */
    bool clients_work;
    bool disconnected[MAX_SERVERS];
    bool holds[MAX_SERVERS][MAX_SERVERS];
    bool holding;       /* some link holds its messages */
    struct event *held; /* messages that wait for cairn_sim_release */
    size_t held_count;
    size_t storage;
    uint64_t delay;

    struct event *events; /* a heap, earliest first */
    size_t event_count;
    size_t event_capacity;
    uint64_t event_order;

    struct server servers[MAX_SERVERS];
    bool cut[MAX_SERVERS][MAX_SERVERS];
    uint64_t cut_until;
    bool down[MAX_SERVERS][MAX_SERVERS]; /* links that a test took down */
    uint64_t messages;                   /* sent so far */
    unsigned seen;                       /* situations that occurred */
    uint32_t members; /* the set that must be in force at the end, or 0 for any */
    unsigned flaky;   /* loses power more often than the others */
    unsigned remote;  /* gets cut off more often than the others */

    bool had_leader[MAX_TERM];
    uint64_t leaders;

    struct client clients[CLIENTS]; /* each has one request open; see client_id */
    uint64_t requests[CLIENTS];     /* the last number that each client gave */
    struct operation operations[MAX_OPERATIONS];
    size_t operation_count;
    uint64_t log[MAX_COMMANDS]; /* what servers have applied so far */
    size_t length;
};

/* The first error ends the run. */
void cairn_sim_fail(struct cairn_sim *cluster, const char *error);

/* Adds a line to the log and to the trace. */
__attribute__((format(printf, 2, 3))) void cairn_sim_note(struct cairn_sim *cluster,
                                                          const char *format, ...);

void cairn_sim_tick(struct cairn_sim *cluster);

/* Lets the event happen at that time. */
void cairn_sim_schedule(struct cairn_sim *cluster, struct event event, uint64_t time);

bool cairn_sim_runs(const struct server *server);

/* Checks what a server says about itself. Call it after every event. */
void cairn_sim_inspect(struct server *server);

void cairn_sim_stop(struct server *server, bool power_loss);

/* Opens the replica on what the disk holds, or returns NULL. */
struct cairn_replica *cairn_sim_open(struct server *server);

/* Fills in the bytes of a command and returns how many. */
size_t cairn_sim_command(const struct cairn_sim *cluster, uint64_t command,
                         uint8_t bytes[MAX_COMMAND]);

void cairn_sim_spoil(struct server *server, uint64_t change);

/* Sends a request of this client. It must not be busy. */
void cairn_sim_begin(struct cairn_sim *cluster, struct client *client, bool append);

/* Runs until every request is done. */
void cairn_sim_expect_progress(struct cairn_sim *cluster);

/* Whether one of these servers leads, and all of them know that they are the
 * members. */
bool cairn_sim_members_are(const struct cairn_sim *cluster, uint32_t members);

#endif
