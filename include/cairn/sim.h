/* SPDX-License-Identifier: Apache-2.0 */
#ifndef CAIRN_SIM_H
#define CAIRN_SIM_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    CAIRN_SIM_POWER_LOSS = 1 << 0,          /* one machine loses power */
    CAIRN_SIM_BLACKOUT = 1 << 1,            /* all machines lose power at once */
    CAIRN_SIM_KILL = 1 << 2,                /* a process dies, its page cache stays */
    CAIRN_SIM_PAUSE = 1 << 3,               /* a process stops running for a while */
    CAIRN_SIM_CUT = 1 << 4,                 /* links go down, in one or both directions */
    CAIRN_SIM_LOSS = 1 << 5,                /* messages get lost */
    CAIRN_SIM_DELAY = 1 << 6,               /* messages repeat or arrive very late */
    CAIRN_SIM_CORRUPTION = 1 << 7,          /* messages arrive changed or cut short */
    CAIRN_SIM_SLOW_DISK = 1 << 8,           /* syncs take long */
    CAIRN_SIM_FAILED_SYNC = 1 << 9,         /* syncs fail */
    CAIRN_SIM_DISK_DAMAGE = 1 << 10,        /* a disk reads back wrong, one at a time */
    CAIRN_SIM_CLOCK_JUMP = 1 << 11,         /* clocks jump forward and drift apart */
    CAIRN_SIM_SNAPSHOT = 1 << 12,           /* snapshots are taken at any time */
    CAIRN_SIM_TRANSFER = 1 << 13,           /* the operator moves the leader */
    CAIRN_SIM_SMALL_DISK = 1 << 14,         /* storage is as small as allowed */
    CAIRN_SIM_MIXED_FAULTS = (1 << 15) - 1, /* any of the above, drawn by chance */
    CAIRN_SIM_MEMBERSHIP = 1 << 15,         /* the operator adds and removes servers */
    CAIRN_SIM_PARTIAL_CUT = 1 << 16,        /* links stay down, a majority is connected */
    CAIRN_SIM_DISK_LOSS = 1 << 17,          /* a server comes back with an empty disk */
    CAIRN_SIM_WRONG_STATE = 1 << 18,        /* the state of one server at a time changes silently */
    CAIRN_SIM_UPGRADE = 1 << 19 /* servers of version 1 start again with the newest one */
};

/* What a run went through. Seen from outside, whatever the servers claim. */
enum {
    CAIRN_SIM_SAW_NEW_LEADER = 1 << 0,       /* a second leader was elected */
    CAIRN_SIM_SAW_TWO_LEADERS = 1 << 1,      /* an old leader did not know of the new one */
    CAIRN_SIM_SAW_RETRY = 1 << 2,            /* a server got an append again after applying it */
    CAIRN_SIM_SAW_LATE_MESSAGE = 1 << 3,     /* one arrived after an election timeout */
    CAIRN_SIM_SAW_BAD_MESSAGE = 1 << 4,      /* one arrived changed or cut short */
    CAIRN_SIM_SAW_TORN_WRITE = 1 << 5,       /* power failed before a sync was over */
    CAIRN_SIM_SAW_UNSYNCED_RESTART = 1 << 6, /* a process read what no sync had covered */
    CAIRN_SIM_SAW_FAILED_SYNC = 1 << 7,
    CAIRN_SIM_SAW_ALL_DOWN = 1 << 8,       /* no server was running */
    CAIRN_SIM_SAW_SNAPSHOT_SENT = 1 << 9,  /* a running server loaded a newer state */
    CAIRN_SIM_SAW_SNAPSHOT_READ = 1 << 10, /* a server started from a snapshot */
    CAIRN_SIM_SAW_MEMBERS_CHANGE = 1 << 11,
    CAIRN_SIM_SAW_LEADER_REMOVED = 1 << 12, /* a leader saw its own removal committed */
    CAIRN_SIM_SAW_DAMAGE = 1 << 13,         /* a server started from a damaged disk */
    CAIRN_SIM_SAW_TWO_DAMAGED = 1 << 14,    /* two disks were bad at a time */
    CAIRN_SIM_SAW_LOST_DISK = 1 << 15,      /* a server started from an empty disk */
    CAIRN_SIM_SAW_REPAIR = 1 << 16,         /* a server got over its damage */
    CAIRN_SIM_SAW_SPACE_REUSED = 1 << 17,   /* more was written than the storage holds */
    CAIRN_SIM_SAW_TRANSFER = 1 << 18,       /* the chosen server led next */
    CAIRN_SIM_SAW_WRONG_STATE = 1 << 19,    /* a server went on with a wrong state */
    CAIRN_SIM_SAW_WRONG_STOPPED = 1 << 20,  /* such a server stopped by itself */
    CAIRN_SIM_SAW_PASSED = 1 << 21,         /* a request took effect before an older one */
    CAIRN_SIM_SAW_TWO_VERSIONS = 1 << 22,   /* members of two versions were running */
    CAIRN_SIM_SAW_NEW_VERSION = 1 << 23,    /* the version in use changed */
    CAIRN_SIM_SITUATIONS = 24
};

/* What the bit stands for, in words. */
const char *cairn_sim_situation(unsigned bit);

struct cairn_sim_options {
    unsigned servers;
    unsigned members; /* how many of them are members at first, 0 for all */
    unsigned faults;
    unsigned command_size;  /* of every command, 0 for many sizes */
    unsigned command_max;   /* the largest that is allowed, 0 for 256 */
    unsigned open_requests; /* that a client may have at a time, 0 for one, at most 3 */
    unsigned version;       /* that the servers have at first, 0 for the newest */
    bool equal_commands;    /* every append sends the same bytes */
};

struct cairn_sim_result {
    const char *error; /* NULL if every property held */
    uint64_t trace;    /* equal for equal runs */
    unsigned seen;     /* the situations that occurred */
};

/* A cluster with clients on one thread. The seed decides everything that is
 * left to chance.
 *
 * At any time, servers must apply the same commands in the same order, each
 * once, and a term must have one leader. In the end, the answers that clients
 * got must fit one log. */
struct cairn_sim;

struct cairn_sim *cairn_sim_new(const struct cairn_sim_options *options, uint64_t seed, FILE *log);

/* Lets the faults strike for a while. */
void cairn_sim_run_faults(struct cairn_sim *cluster);

/* Ends all faults. The cluster has to finish all requests and bring all
 * members to the same log. */
void cairn_sim_recover(struct cairn_sim *cluster);

struct cairn_sim_result cairn_sim_finish(struct cairn_sim *cluster);

/* The rest is for tests that set up one situation step by step. Whatever they
 * stop, cut or hold back goes on when the cluster recovers. */

unsigned cairn_sim_servers(const struct cairn_sim *cluster);

void cairn_sim_run_for(struct cairn_sim *cluster, uint64_t ticks);

/* Ends the run with this error unless the condition holds. */
void cairn_sim_expect(struct cairn_sim *cluster, bool condition, const char *otherwise);

/* Whether all of these situations have occurred. */
bool cairn_sim_saw(const struct cairn_sim *cluster, unsigned situations);

/* How many messages servers have sent to each other so far. */
uint64_t cairn_sim_messages(const struct cairn_sim *cluster);

/* Returns the leader that a majority follows, once there is one. */
unsigned cairn_sim_wait_for_leader(struct cairn_sim *cluster);
unsigned cairn_sim_wait_for_another_leader(struct cairn_sim *cluster, unsigned old);

/* Whether this server says that it leads. */
bool cairn_sim_leads(const struct cairn_sim *cluster, unsigned server);

/* Asks the leader to hand over, and expects the chosen server to lead soon. */
void cairn_sim_transfer(struct cairn_sim *cluster, unsigned to);

/* Appends a command and waits for the answer. */
void cairn_sim_append(struct cairn_sim *cluster);

/* Reads, and expects this length. */
void cairn_sim_expect_length(struct cairn_sim *cluster, uint64_t length);

/* Sends a read to one server. The client tries others later. */
void cairn_sim_read_from(struct cairn_sim *cluster, unsigned server);

/* Sends one request to one server. Returns whether it gave any answer before
 * an election timeout passed, be it only to try another server. */
bool cairn_sim_answers(struct cairn_sim *cluster, unsigned server, bool append);

/* Sends a command to one server and returns once that server writes it, or
 * after a while. The client does not try again until the cluster recovers. */
void cairn_sim_append_until_written(struct cairn_sim *cluster, unsigned server);

/* Appends to one server until a command is not done any more, and expects that before so
 * many. That client does not try again until the cluster recovers. */
void cairn_sim_append_until_declined(struct cairn_sim *cluster, unsigned server, unsigned most);

/* Sends a command to one server and expects that no server applies any for so
 * long. */
void cairn_sim_expect_no_append(struct cairn_sim *cluster, unsigned server, uint64_t ticks);

/* Appends a command, but the client never hears that it is done. It asks again
 * with cairn_sim_retry, which waits for the answer. */
void cairn_sim_append_unheard(struct cairn_sim *cluster);
void cairn_sim_retry(struct cairn_sim *cluster);

/* The network delivers the first append of the first client once more, to every server. */
void cairn_sim_repeat_first_append(struct cairn_sim *cluster);

/* Sends every server a command that is one byte too large, and expects that none adds it. */
void cairn_sim_append_too_much(struct cairn_sim *cluster);

/* Returns once a server applies another command, or after a while. */
void cairn_sim_wait_until_applied(struct cairn_sim *cluster, unsigned server);

/* A disconnected server reaches neither servers nor clients. */
void cairn_sim_disconnect(struct cairn_sim *cluster, unsigned server);
void cairn_sim_connect(struct cairn_sim *cluster, unsigned server);

/* Takes down one direction of a link. */
void cairn_sim_cut(struct cairn_sim *cluster, unsigned from, unsigned to);

/* Keeps back the messages between two servers, and lets them arrive late. */
void cairn_sim_hold(struct cairn_sim *cluster, unsigned a, unsigned b);
void cairn_sim_release(struct cairn_sim *cluster);

void cairn_sim_power_off(struct cairn_sim *cluster, unsigned server);
void cairn_sim_power_on(struct cairn_sim *cluster, unsigned server);

/* All servers lose power and start again. */
void cairn_sim_restart(struct cairn_sim *cluster);

/* The server still gets messages and requests, but no time passes for it. */
void cairn_sim_stop_clock(struct cairn_sim *cluster, unsigned server);
void cairn_sim_start_clock(struct cairn_sim *cluster, unsigned server);

/* Asks every running server for a snapshot. */
void cairn_sim_compact(struct cairn_sim *cluster);

/* How many commands the last snapshot holds that this server uses. */
uint64_t cairn_sim_agreed(const struct cairn_sim *cluster, unsigned server);

/* Changes the state of the application, and nobody is told. Equal numbers make
 * equal changes. The server needs to have applied something. */
void cairn_sim_spoil_state(struct cairn_sim *cluster, unsigned server, unsigned which);
bool cairn_sim_state_is_right(const struct cairn_sim *cluster, unsigned server);

/* Asks for snapshots until every running server has the right state. */
void cairn_sim_expect_right_states(struct cairn_sim *cluster);

/* The server has this version from its next start on. */
void cairn_sim_set_version(struct cairn_sim *cluster, unsigned server, unsigned version);

/* Whether all running servers use this version of messages and storage. */
bool cairn_sim_version_is(const struct cairn_sim *cluster, unsigned version);

/* Only while the power is off. Whether the server can be opened as it is. */
bool cairn_sim_opens(struct cairn_sim *cluster, unsigned server);

/* Only while the power is off. */
void cairn_sim_replace_disk(struct cairn_sim *cluster, unsigned server);

/* Whether the disk of this server is still bad or lost, as far as it says itself. */
bool cairn_sim_is_damaged(const struct cairn_sim *cluster, unsigned server);

/* Marks what reaches the disk in between. */
void cairn_sim_start_marking(struct cairn_sim *cluster, unsigned server);
void cairn_sim_stop_marking(struct cairn_sim *cluster, unsigned server);

/* Damages one marked write: the last one for 0, the one before for 1, and so
 * on, over and over. There must be one. */
void cairn_sim_damage_write(struct cairn_sim *cluster, unsigned server, unsigned which);

/* Damages a command wherever the disk holds it, or mends it again. The first command that
 * clients sent is 1. Commands must differ and be at least 16 bytes long. */
void cairn_sim_damage_command(struct cairn_sim *cluster, unsigned server, unsigned number);
void cairn_sim_mend_command(struct cairn_sim *cluster, unsigned server, unsigned number);

/* Whether a sync has put this command on the disk. */
bool cairn_sim_has_command(struct cairn_sim *cluster, unsigned server, unsigned number);

/* The same for the newest snapshot on the disk, together with whatever else is left of the
 * commands that it replaced. */
void cairn_sim_damage_snapshot(struct cairn_sim *cluster, unsigned server);
void cairn_sim_mend_snapshot(struct cairn_sim *cluster, unsigned server);

/* Damages one bit of a byte that is not zero, or a stretch as long as a replica
 * must survive. They begin at or after this place, counted over and over. */
void cairn_sim_flip_bit(struct cairn_sim *cluster, unsigned server, uint64_t which);
void cairn_sim_damage_stretch(struct cairn_sim *cluster, unsigned server, uint64_t which);

/* From now on each sync of this server takes several election timeouts. */
void cairn_sim_slow_down(struct cairn_sim *cluster, unsigned server);

/* The next sync of this server fails. */
void cairn_sim_fail_next_sync(struct cairn_sim *cluster, unsigned server);

/* Asks for these members until they are in force. They may differ from the
 * last ones by one server. */
void cairn_sim_change_members(struct cairn_sim *cluster, uint32_t members);

/* Asks one server once, and does not wait. */
void cairn_sim_ask_for_members(struct cairn_sim *cluster, unsigned server, uint32_t members);

#ifdef __cplusplus
}
#endif

#endif
