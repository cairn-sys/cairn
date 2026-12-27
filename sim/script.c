/* SPDX-License-Identifier: Apache-2.0 */
#include "cluster.h"

#include <stdlib.h>
#include <string.h>

/* ---- leaders ---- */

/* Whether a majority of its members follows this leader. */
static bool is_followed(const struct cairn_sim *cluster, unsigned leader)
{
    const struct server *server = &cluster->servers[leader];
    uint32_t members = cairn_look(server->replica).members;
    uint32_t followers = 0;

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        if (cluster->servers[i].term == server->leads) {
            followers |= 1u << i;
        }
    }
    return 2 * __builtin_popcount(followers & members) > __builtin_popcount(members);
}

unsigned cairn_sim_wait_for_leader(struct cairn_sim *cluster)
{
    uint64_t end = cluster->now + RECOVERY;

    while (cluster->error == NULL && cluster->now < end) {
        unsigned leader = 0;

        for (unsigned i = 1; i < cluster->options.servers; i++) {
            if (cluster->servers[i].leads > cluster->servers[leader].leads) {
                leader = i;
            }
        }
        if (cluster->servers[leader].leads != 0 && is_followed(cluster, leader)) {
            return leader;
        }
        cairn_sim_tick(cluster);
    }
    cairn_sim_fail(cluster, "no leader was elected");
    return 0;
}

unsigned cairn_sim_wait_for_another_leader(struct cairn_sim *cluster, unsigned old)
{
    uint64_t end = cluster->now + RECOVERY;

    while (cluster->error == NULL && cluster->now < end) {
        unsigned leader = cairn_sim_wait_for_leader(cluster);

        if (leader != old) {
            return leader;
        }
        cairn_sim_tick(cluster);
    }
    cairn_sim_fail(cluster, "the leader was not replaced");
    return old;
}

void cairn_sim_transfer(struct cairn_sim *cluster, unsigned to)
{
    unsigned leader = cairn_sim_wait_for_leader(cluster);

    if (cluster->error != NULL || leader == to) {
        return;
    }
    cairn_sim_note(cluster, "server %u is asked to hand over to %u", leader, to);
    cluster->servers[to].chosen_until = cluster->now + 3 * ELECTION;
    cairn_transfer(cluster->servers[leader].replica, to);
    cairn_sim_run_for(cluster, 3 * ELECTION);
    if (cluster->servers[to].leads == 0) {
        cairn_sim_fail(cluster, "a transfer did not reach the chosen server");
    }
}

/* ---- clients ---- */

/* A client that can send the next request, or NULL once the run has failed. */
static struct client *idle_client(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < CLIENTS && cluster->error == NULL; i++) {
        if (!cluster->clients[i].busy && cluster->operation_count < MAX_OPERATIONS) {
            return &cluster->clients[i];
        }
    }
    cairn_sim_fail(cluster, "the test has no client left");
    return NULL;
}

static struct client *ask(struct cairn_sim *cluster, unsigned server, bool append)
{
    struct client *client = idle_client(cluster);

    if (client != NULL) {
        client->server = server;
        cairn_sim_begin(cluster, client, append);
    }
    return client;
}

void cairn_sim_append(struct cairn_sim *cluster)
{
    struct client *client = idle_client(cluster);

    uint64_t end = cluster->now + RECOVERY;

    if (client == NULL) {
        return;
    }
    cairn_sim_begin(cluster, client, true);
    while (cluster->error == NULL && client->busy && cluster->now < end) {
        cairn_sim_tick(cluster);
    }
    cairn_sim_expect(cluster, !client->busy, "a connected majority makes no progress");
}

void cairn_sim_append_too_much(struct cairn_sim *cluster)
{
    static const uint8_t command[MAX_COMMAND + 1];
    uint64_t request = ++cluster->requests[0];

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        if (cairn_sim_runs(&cluster->servers[i])) {
            cairn_append(cluster->servers[i].replica, 1, request, request, command,
                         cluster->options.command_max + 1);
            cairn_sim_inspect(&cluster->servers[i]);
        }
    }
    cairn_sim_run_for(cluster, ELECTION); /* whoever applied it would fail */
}

void cairn_sim_expect_length(struct cairn_sim *cluster, uint64_t length)
{
    struct client *client = idle_client(cluster);

    if (client != NULL) {
        cairn_sim_begin(cluster, client, false);
        cairn_sim_expect_progress(cluster);
        cairn_sim_expect(cluster, cluster->operations[client->operation].length == length,
                         "a read returned the wrong length");
    }
}

void cairn_sim_read_from(struct cairn_sim *cluster, unsigned server)
{
    ask(cluster, server, false);
    cairn_sim_run_for(cluster, 2 * NETWORK_DELAY + 1);
}

bool cairn_sim_answers(struct cairn_sim *cluster, unsigned server, bool append)
{
    struct client *client = ask(cluster, server, append);
    uint64_t end = cluster->now + ELECTION;
    bool answered;

    if (client == NULL) {
        return false;
    }
    client->silent = true;
    while (cluster->error == NULL && !client->answered && cluster->now < end) {
        cairn_sim_tick(cluster);
    }
    answered = client->answered;
    client->silent = false;
    cairn_sim_expect_progress(cluster);
    return answered;
}

void cairn_sim_append_until_declined(struct cairn_sim *cluster, unsigned server, unsigned most)
{
    for (unsigned i = 0; cluster->error == NULL && i < most; i++) {
        struct client *client = ask(cluster, server, true);
        uint64_t end = cluster->now + ELECTION;

        if (client == NULL) {
            return;
        }
        client->silent = true;
        while (cluster->error == NULL && client->busy && cluster->now < end) {
            cairn_sim_tick(cluster);
        }
        if (client->busy) {
            return;
        }
        client->silent = false;
    }
    cairn_sim_fail(cluster, "a server took more commands than its storage can hold");
}

bool cairn_sim_leads(const struct cairn_sim *cluster, unsigned server)
{
    return cairn_sim_runs(&cluster->servers[server]) && cluster->servers[server].leads != 0;
}

void cairn_sim_repeat_first_append(struct cairn_sim *cluster)
{
    uint8_t command[MAX_COMMAND];
    size_t size = cairn_sim_command(cluster, cluster->log[0], command);

    cluster->seen |= CAIRN_SIM_SAW_RETRY;
    for (unsigned i = 0; cluster->error == NULL && i < cluster->options.servers; i++) {
        struct server *server = &cluster->servers[i];

        if (cairn_sim_runs(server)) {
            cairn_append(server->replica, cluster->log[0] >> 32, 1, 1, command, size);
            cairn_sim_inspect(server);
        }
    }
}

uint64_t cairn_sim_agreed(const struct cairn_sim *cluster, unsigned server)
{
    const struct server *s = &cluster->servers[server];

    return s->replica != NULL ? cairn_look(s->replica).agreed : 0;
}

void cairn_sim_append_until_written(struct cairn_sim *cluster, unsigned server)
{
    const struct disk *disk = cluster->servers[server].disk;
    uint64_t writes = cairn_sim_disk_writes(disk);
    uint64_t end = cluster->now + ELECTION;
    struct client *client = ask(cluster, server, true);

    if (client == NULL) {
        return;
    }
    client->silent = true;
    while (cluster->error == NULL && cluster->now < end && cairn_sim_disk_writes(disk) == writes) {
        cairn_sim_tick(cluster);
    }
}

void cairn_sim_expect_no_append(struct cairn_sim *cluster, unsigned server, uint64_t ticks)
{
    size_t length = cluster->length;
    struct client *client = ask(cluster, server, true);

    cairn_sim_run_for(cluster, ticks);
    if (client != NULL) {
        cairn_sim_expect(cluster, client->busy && cluster->length == length,
                         "an append was done without a majority");
    }
}

void cairn_sim_append_unheard(struct cairn_sim *cluster)
{
    struct client *client = idle_client(cluster);
    uint64_t end = cluster->now + RECOVERY;

    if (client == NULL) {
        return;
    }
    client->deaf = true;
    cairn_sim_begin(cluster, client, true);
    while (cluster->error == NULL && !client->silent && cluster->now < end) {
        cairn_sim_tick(cluster);
    }
    cairn_sim_expect(cluster, client->silent, "an append got no answer");
}

void cairn_sim_retry(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < CLIENTS; i++) {
        struct client *client = &cluster->clients[i];

        if (client->deaf) {
            client->deaf = false;
            client->silent = false;
            client->retries_at = cluster->now;
        }
    }
    cairn_sim_expect_progress(cluster);
}

void cairn_sim_wait_until_applied(struct cairn_sim *cluster, unsigned server)
{
    size_t length = cluster->servers[server].length;
    uint64_t end = cluster->now + 5 * ELECTION;

    while (cluster->error == NULL && cluster->now < end &&
           cluster->servers[server].length <= length) {
        cairn_sim_tick(cluster);
    }
}

/* ---- network ---- */

void cairn_sim_disconnect(struct cairn_sim *cluster, unsigned server)
{
    cluster->disconnected[server] = true;
    cairn_sim_note(cluster, "server %u is disconnected", server);
}

void cairn_sim_connect(struct cairn_sim *cluster, unsigned server)
{
    cluster->disconnected[server] = false;
    cairn_sim_note(cluster, "server %u is connected", server);
}

void cairn_sim_cut(struct cairn_sim *cluster, unsigned from, unsigned to)
{
    cluster->down[from][to] = true;
    cairn_sim_note(cluster, "server %u no longer hears server %u", to, from);
}

void cairn_sim_hold(struct cairn_sim *cluster, unsigned a, unsigned b)
{
    cluster->holding = true;
    cluster->holds[a][b] = true;
    cluster->holds[b][a] = true;
    cairn_sim_note(cluster, "messages between servers %u and %u are held", a, b);
}

void cairn_sim_release(struct cairn_sim *cluster)
{
    cluster->holding = false;
    memset(cluster->holds, 0, sizeof(cluster->holds));
    cairn_sim_note(cluster, "%zu held messages are released", cluster->held_count);
    for (size_t i = 0; i < cluster->held_count; i++) {
        cairn_sim_schedule(cluster, cluster->held[i], cluster->now + 1);
    }
    cluster->held_count = 0;
}

/* ---- machines ---- */

void cairn_sim_power_off(struct cairn_sim *cluster, unsigned server)
{
    cairn_sim_stop(&cluster->servers[server], true);
    cluster->servers[server].starts_at = UINT64_MAX;
}

void cairn_sim_power_on(struct cairn_sim *cluster, unsigned server)
{
    cluster->servers[server].starts_at = 0;
}

void cairn_sim_restart(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        cairn_sim_power_off(cluster, i);
    }
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        cairn_sim_power_on(cluster, i);
    }
}

void cairn_sim_stop_clock(struct cairn_sim *cluster, unsigned server)
{
    cluster->servers[server].clock_stopped = true;
    cairn_sim_note(cluster, "the clock of server %u stops", server);
}

void cairn_sim_start_clock(struct cairn_sim *cluster, unsigned server)
{
    cluster->servers[server].clock_stopped = false;
    cairn_sim_note(cluster, "the clock of server %u goes on", server);
}

void cairn_sim_compact(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        struct server *server = &cluster->servers[i];

        if (cairn_sim_runs(server)) {
            cairn_compact(server->replica);
            cairn_sim_inspect(server);
        }
    }
}

void cairn_sim_spoil_state(struct cairn_sim *cluster, unsigned server, unsigned which)
{
    if (!cairn_sim_runs(&cluster->servers[server]) || cluster->servers[server].length == 0) {
        cairn_sim_fail(cluster, "the test found no state to change");
        return;
    }
    cairn_sim_spoil(&cluster->servers[server], which);
}

bool cairn_sim_state_is_right(const struct cairn_sim *cluster, unsigned server)
{
    return !cluster->servers[server].wrong;
}

void cairn_sim_expect_right_states(struct cairn_sim *cluster)
{
    uint64_t end = cluster->now + RECOVERY;

    while (cluster->error == NULL && cluster->now < end) {
        bool right = true;

        for (unsigned i = 0; i < cluster->options.servers; i++) {
            right &= cairn_sim_state_is_right(cluster, i);
        }
        if (right) {
            return;
        }
        if (cluster->now % HEARTBEAT == 0) {
            cairn_sim_compact(cluster);
        }
        cairn_sim_tick(cluster);
    }
    cairn_sim_fail(cluster, "a wrong state was never found");
}

void cairn_sim_set_version(struct cairn_sim *cluster, unsigned server, unsigned version)
{
    cluster->servers[server].version = version;
    cairn_sim_note(cluster, "server %u will have version %u", server, version);
}

bool cairn_sim_version_is(const struct cairn_sim *cluster, unsigned version)
{
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        const struct server *server = &cluster->servers[i];

        if (server->replica != NULL && server->version_in_use != version) {
            return false;
        }
    }
    return true;
}

bool cairn_sim_opens(struct cairn_sim *cluster, unsigned server)
{
    struct cairn_replica *replica = cairn_sim_open(&cluster->servers[server]);

    if (replica != NULL) {
        cairn_close(replica);
    }
    return replica != NULL;
}

/* ---- disks ---- */

bool cairn_sim_is_damaged(const struct cairn_sim *cluster, unsigned server)
{
    return cluster->servers[server].damaged;
}

void cairn_sim_start_marking(struct cairn_sim *cluster, unsigned server)
{
    cairn_sim_disk_start_marking(cluster->servers[server].disk);
}

void cairn_sim_stop_marking(struct cairn_sim *cluster, unsigned server)
{
    cairn_sim_disk_stop_marking(cluster->servers[server].disk);
}

void cairn_sim_damage_write(struct cairn_sim *cluster, unsigned server, unsigned which)
{
    struct disk *disk = cluster->servers[server].disk;
    size_t count = cairn_sim_disk_marked(disk);

    if (count == 0 || !cairn_sim_disk_damage_write(disk, (unsigned)(which % count))) {
        cairn_sim_fail(cluster, "the test found no write to damage");
        return;
    }
    cluster->servers[server].damaged = true;
    cairn_sim_note(cluster, "write %u on the disk of server %u gets damaged",
                   (unsigned)(which % count), server);
}

static void exchange(struct cairn_sim *cluster, unsigned server, const uint8_t *good, size_t size,
                     bool mend, const char *what)
{
    uint8_t bad[MAX_COMMANDS * sizeof(uint64_t)];

    if (size < 16) {
        cairn_sim_fail(cluster, "the test wants to damage too few bytes to find them");
        return;
    }
    memcpy(bad, good, size);
    bad[size / 2] ^= 1;
    if (cairn_sim_disk_exchange(cluster->servers[server].disk, mend ? bad : good, mend ? good : bad,
                                size) == 0) {
        cairn_sim_fail(cluster, "the test did not find on the disk what it wants to damage");
        return;
    }
    cluster->servers[server].damaged = !mend;
    cairn_sim_note(cluster, "%s on the disk of server %u is %s", what, server,
                   mend ? "mended" : "damaged");
}

static uint64_t nth_command(const struct cairn_sim *cluster, unsigned number)
{
    for (size_t i = 0; i < cluster->operation_count && number > 0; i++) {
        if (cluster->operations[i].command != 0 && --number == 0) {
            return cluster->operations[i].command;
        }
    }
    return 0;
}

static void exchange_command(struct cairn_sim *cluster, unsigned server, unsigned number, bool mend)
{
    uint8_t bytes[MAX_COMMAND];
    uint64_t command = nth_command(cluster, number);
    char name[32];

    snprintf(name, sizeof(name), "command %llu.%llu", (unsigned long long)(command >> 32),
             (unsigned long long)(command & UINT32_MAX));
    exchange(cluster, server, bytes, cairn_sim_command(cluster, command, bytes), mend, name);
}

bool cairn_sim_has_command(struct cairn_sim *cluster, unsigned server, unsigned number)
{
    uint8_t bytes[MAX_COMMAND];
    size_t size = cairn_sim_command(cluster, nth_command(cluster, number), bytes);

    return cairn_sim_disk_exchange(cluster->servers[server].disk, bytes, bytes, size) > 0;
}

void cairn_sim_damage_command(struct cairn_sim *cluster, unsigned server, unsigned number)
{
    exchange_command(cluster, server, number, false);
}

void cairn_sim_mend_command(struct cairn_sim *cluster, unsigned server, unsigned number)
{
    exchange_command(cluster, server, number, true);
}

static void exchange_snapshot(struct cairn_sim *cluster, unsigned server, bool mend)
{
    struct server *owner = &cluster->servers[server];
    uint8_t good[MAX_COMMAND];
    uint8_t bad[MAX_COMMAND];

    /* A snapshot holds the numbers of the commands before it, so the longest is the newest. */
    if (!mend) {
        owner->bad_snapshot = cluster->length;
        while (owner->bad_snapshot > 2 &&
               cairn_sim_disk_exchange(owner->disk, cluster->log, cluster->log,
                                       owner->bad_snapshot * sizeof(cluster->log[0])) == 0) {
            owner->bad_snapshot--;
        }
    }
    exchange(cluster, server, (const uint8_t *)cluster->log,
             owner->bad_snapshot * sizeof(cluster->log[0]), mend, "the snapshot");
    for (size_t i = 0; i < owner->bad_snapshot; i++) {
        size_t size = cairn_sim_command(cluster, cluster->log[i], good);

        if (size >= 16) {
            memcpy(bad, good, size);
            bad[size / 2] ^= 1;
            cairn_sim_disk_exchange(cluster->servers[server].disk, mend ? bad : good,
                                    mend ? good : bad, size);
        }
    }
}

void cairn_sim_damage_snapshot(struct cairn_sim *cluster, unsigned server)
{
    exchange_snapshot(cluster, server, false);
}

void cairn_sim_mend_snapshot(struct cairn_sim *cluster, unsigned server)
{
    exchange_snapshot(cluster, server, true);
}

static void damage_stretch(struct cairn_sim *cluster, unsigned server, uint64_t offset, size_t size,
                           uint8_t bits)
{
    cairn_sim_disk_invert(cluster->servers[server].disk, offset, size, bits);
    cluster->servers[server].damaged = true;
    cairn_sim_note(cluster, "%zu bytes from %llu on the disk of server %u get damaged", size,
                   (unsigned long long)offset, server);
}

void cairn_sim_flip_bit(struct cairn_sim *cluster, unsigned server, uint64_t which)
{
    const struct disk *disk = cluster->servers[server].disk;
    uint64_t offset = cairn_sim_disk_next_byte(disk, which / 8);

    damage_stretch(cluster, server, offset, 1, (uint8_t)(1u << which % 8));
}

void cairn_sim_damage_stretch(struct cairn_sim *cluster, unsigned server, uint64_t which)
{
    uint64_t offset = which % cairn_sim_disk_used(cluster->servers[server].disk);

    damage_stretch(cluster, server, offset, CAIRN_DAMAGE, 0xff);
}

void cairn_sim_slow_down(struct cairn_sim *cluster, unsigned server)
{
    cluster->servers[server].always_slow = true;
}

void cairn_sim_fail_next_sync(struct cairn_sim *cluster, unsigned server)
{
    cluster->servers[server].next_sync_fails = true;
}

/* ---- members ---- */

static void ask_for_members(struct server *server, uint32_t members)
{
    cairn_sim_note(server->cluster, "server %u is asked for members %x", server->id, members);
    cairn_change(server->replica, members);
    cairn_sim_inspect(server);
}

void cairn_sim_ask_for_members(struct cairn_sim *cluster, unsigned server, uint32_t members)
{
    cluster->members = 0;
    if (cluster->error == NULL && cairn_sim_runs(&cluster->servers[server])) {
        ask_for_members(&cluster->servers[server], members);
    }
}

void cairn_sim_change_members(struct cairn_sim *cluster, uint32_t members)
{
    uint64_t end = cluster->now + RECOVERY;

    while (cluster->error == NULL && cluster->now < end) {
        if (cairn_sim_members_are(cluster, members)) {
            cluster->members = members;
            return;
        }
        for (unsigned i = 0; i < cluster->options.servers && cluster->now % HEARTBEAT == 0; i++) {
            if (cairn_sim_runs(&cluster->servers[i]) && cluster->servers[i].leads != 0) {
                ask_for_members(&cluster->servers[i], members);
            }
        }
        cairn_sim_tick(cluster);
    }
    cairn_sim_fail(cluster, "the members were not changed");
}
