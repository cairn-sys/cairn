/* SPDX-License-Identifier: Apache-2.0 */
#include "cluster.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* How often things go wrong: one in this many ticks, messages or syncs. */
enum {
    RARE = 400,
    UNCOMMON = 200,
    COMMON = 60,
    MESSAGE_LOST = 8,
    MESSAGE_REPEATED = 8,
    MESSAGE_LATE = 12,
    MESSAGE_CORRUPTED = 30,
    MESSAGE_CUT_SHORT = 60,
    SYNC_FAILS = 40,
    POWER_LOSS_AT_SYNC = 40,
    POWER_LOSS_AT_SYNC_OF_FLAKY = 6
};

static bool one_in(struct cairn_sim *cluster, uint64_t n)
{
    return random_one_in(&cluster->random, n);
}

static uint64_t below(struct cairn_sim *cluster, uint64_t limit)
{
    return random_below(&cluster->random, limit);
}

static bool active(const struct cairn_sim *cluster, unsigned fault)
{
    return (cluster->faults & fault) != 0;
}

static void add_to_trace(struct cairn_sim *cluster, const void *data, size_t size)
{
    const uint8_t *bytes = data;

    for (size_t i = 0; i < size; i++) {
        cluster->trace = (cluster->trace ^ bytes[i]) * 0x100000001b3u;
    }
}

void cairn_sim_note(struct cairn_sim *cluster, const char *format, ...)
{
    char line[160];
    va_list args;
    int size;

    va_start(args, format);
    size = vsnprintf(line, sizeof(line), format, args);
    va_end(args);
    if (size < 0 || (size_t)size >= sizeof(line)) {
        abort();
    }
    add_to_trace(cluster, &cluster->now, sizeof(cluster->now));
    add_to_trace(cluster, line, (size_t)size);
    if (cluster->output != NULL) {
        fprintf(cluster->output, "%6llu  %s\n", (unsigned long long)cluster->now, line);
    }
}

void cairn_sim_fail(struct cairn_sim *cluster, const char *error)
{
    if (cluster->error == NULL) {
        cluster->error = error;
        cairn_sim_note(cluster, "error: %s", error);
    }
}

static void saw(struct cairn_sim *cluster, unsigned situation) { cluster->seen |= situation; }

static bool is_earlier(const struct event *a, const struct event *b)
{
    return a->time < b->time || (a->time == b->time && a->order < b->order);
}

void cairn_sim_schedule(struct cairn_sim *cluster, struct event event, uint64_t time)
{
    size_t i = cluster->event_count++;

    if (cluster->event_count > cluster->event_capacity) {
        cluster->event_capacity = 2 * cluster->event_capacity + 64;
        cluster->events =
            realloc(cluster->events, cluster->event_capacity * sizeof(cluster->events[0]));
        if (cluster->events == NULL) {
            abort();
        }
    }
    event.time = time;
    event.order = cluster->event_order++;
    while (i > 0 && is_earlier(&event, &cluster->events[(i - 1) / 2])) {
        cluster->events[i] = cluster->events[(i - 1) / 2];
        i = (i - 1) / 2;
    }
    cluster->events[i] = event;
}

static struct event pop_event(struct cairn_sim *cluster)
{
    struct event first = cluster->events[0];
    struct event last = cluster->events[--cluster->event_count];
    size_t i = 0;

    for (;;) {
        size_t child = 2 * i + 1;

        if (child >= cluster->event_count) {
            break;
        }
        if (child + 1 < cluster->event_count &&
            is_earlier(&cluster->events[child + 1], &cluster->events[child])) {
            child++;
        }
        if (!is_earlier(&cluster->events[child], &last)) {
            break;
        }
        cluster->events[i] = cluster->events[child];
        i = child;
    }
    cluster->events[i] = last;
    return first;
}

static uint8_t *copy_of(const void *data, size_t size)
{
    uint8_t *copy = malloc(size > 0 ? size : 1);

    if (copy == NULL) {
        abort();
    }
    if (size > 0) {
        memcpy(copy, data, size);
    }
    return copy;
}

/* A command is recognised by its client and request. Its bytes follow from
 * them, so that a wrong byte is noticed. Sizes go from empty to the largest. */
static uint64_t command_id(uint64_t client, uint64_t request) { return client << 32 | request; }

static size_t make_command(const struct cairn_sim *cluster, uint64_t client, uint64_t request,
                           uint8_t command[MAX_COMMAND])
{
    const size_t sizes[] = {8, 0, 1, 64, 7, cluster->options.command_max, 33};
    struct random bytes = {command_id(client, request) + cluster->seed};
    size_t size = sizes[random_below(&bytes, sizeof(sizes) / sizeof(sizes[0]))];

    if (cluster->options.command_size != 0 || cluster->options.equal_commands) {
        size = cluster->options.command_size;
    }
    if (cluster->options.equal_commands) {
        memset(command, 1, size);
        return size;
    }
    for (size_t i = 0; i < size; i++) {
        command[i] = (uint8_t)random_next(&bytes);
    }
    return size;
}

size_t cairn_sim_command(const struct cairn_sim *cluster, uint64_t command,
                         uint8_t bytes[MAX_COMMAND])
{
    return make_command(cluster, command >> 32, command & UINT32_MAX, bytes);
}

static bool is_command(const struct cairn_sim *cluster, uint64_t client, uint64_t request,
                       const void *data, size_t size)
{
    uint8_t expected[MAX_COMMAND];

    return make_command(cluster, client, request, expected) == size &&
           (size == 0 || memcmp(expected, data, size) == 0);
}

static void host_send(void *context, uint32_t to, const void *message, size_t size)
{
    struct server *server = context;
    struct cairn_sim *cluster = server->cluster;
    int copies = active(cluster, CAIRN_SIM_DELAY) && one_in(cluster, MESSAGE_REPEATED) ? 2 : 1;

    if (to >= cluster->options.servers || to == server->id) {
        cairn_sim_fail(cluster, "a server sent a message to nobody");
        return;
    }
    if (cluster->event_count > MAX_EVENTS) {
        cairn_sim_fail(cluster, "servers flood the network");
        return;
    }
    add_to_trace(cluster, message, size);
    cluster->messages++;
    for (int i = 0; i < copies; i++) {
        struct event event = {
            .type = MESSAGE, .from = server->id, .to = to, .size = size, .sent = cluster->now};
        uint64_t delay =
            below(cluster, active(cluster, CAIRN_SIM_DELAY) ? cluster->delay : NETWORK_DELAY);

        if (active(cluster, CAIRN_SIM_LOSS) && one_in(cluster, MESSAGE_LOST)) {
            continue;
        }
        if (active(cluster, CAIRN_SIM_DELAY) && one_in(cluster, MESSAGE_LATE)) {
            delay = below(cluster, 10 * ELECTION);
        }
        if (active(cluster, CAIRN_SIM_CORRUPTION) && one_in(cluster, MESSAGE_CUT_SHORT)) {
            event.size = below(cluster, size + 1);
            event.bad = event.size != size;
        }
        event.data = copy_of(message, event.size);
        if (active(cluster, CAIRN_SIM_CORRUPTION) && event.size > 0 &&
            one_in(cluster, MESSAGE_CORRUPTED)) {
            event.data[below(cluster, event.size)] ^= (uint8_t)(1u << below(cluster, 8));
            event.bad = true;
        }
        cairn_sim_schedule(cluster, event, cluster->now + 1 + delay);
    }
}

static void host_write(void *context, uint64_t offset, const void *data, size_t size)
{
    struct server *server = context;

    if (offset > server->cluster->storage || size > server->cluster->storage - offset ||
        !cairn_sim_disk_write(server->disk, offset, data, size)) {
        cairn_sim_fail(server->cluster, "a server wrote outside its storage");
    }
}

static void host_sync(void *context, uint64_t ticket)
{
    struct server *server = context;
    struct cairn_sim *cluster = server->cluster;
    struct event event = {.type = SYNC_DONE,
                          .to = server->id,
                          .life = server->life,
                          .ticket = ticket,
                          .writes = cairn_sim_disk_writes(server->disk)};
    uint64_t delay = below(cluster, SYNC_DELAY);

    if (server->always_slow) {
        delay = 5 * ELECTION + below(cluster, 5 * ELECTION);
    } else if (active(cluster, CAIRN_SIM_SLOW_DISK) && server->slow) {
        delay = 20 + below(cluster, 100);
    }
    if (server->sync_ends_at < cluster->now + 1 + delay) {
        server->sync_ends_at = cluster->now + 1 + delay;
    }
    cairn_sim_schedule(cluster, event, server->sync_ends_at);

    /* Power fails most usefully just before a sync completes. */
    if (active(cluster, CAIRN_SIM_POWER_LOSS) && server->loses_power_at <= cluster->now &&
        one_in(cluster,
               server->id == cluster->flaky ? POWER_LOSS_AT_SYNC_OF_FLAKY : POWER_LOSS_AT_SYNC)) {
        server->loses_power_at = cluster->now + 1 + below(cluster, delay + 2);
    }
}

static void host_read(void *context, uint64_t offset, void *data, size_t size)
{
    struct server *server = context;

    cairn_sim_disk_read(server->disk, offset, data, size);
}

static void host_stop(void *context)
{
    struct server *server = context;

    if (server->wrong) {
        saw(server->cluster, CAIRN_SIM_SAW_WRONG_STOPPED);
    } else if (!server->sync_failed) {
        cairn_sim_fail(server->cluster, "a server stopped although nothing was wrong with it");
    }
    server->must_stop = true;
}

static bool is_applied(const struct cairn_sim *cluster, uint64_t command)
{
    for (size_t i = 0; i < cluster->length; i++) {
        if (cluster->log[i] == command) {
            return true;
        }
    }
    return false;
}

static void host_apply(void *context, uint64_t position, uint64_t client, uint64_t request,
                       const void *command, size_t size)
{
    struct server *server = context;
    struct cairn_sim *cluster = server->cluster;
    uint64_t id = command_id(client, request);

    cairn_sim_note(cluster, "server %u applies %llu.%llu at %llu", server->id,
                   (unsigned long long)client, (unsigned long long)request,
                   (unsigned long long)position);
    if (!is_command(cluster, client, request, command, size)) {
        cairn_sim_fail(cluster, "a server applied a damaged command");
    } else if (position != server->length + 1 || position > MAX_COMMANDS) {
        cairn_sim_fail(cluster, "a server skipped or repeated a position");
    } else if (position <= cluster->length && cluster->log[position - 1] != id) {
        cairn_sim_fail(cluster, "two servers applied different commands at one position");
    } else if (position > cluster->length && is_applied(cluster, id)) {
        cairn_sim_fail(cluster, "a command was applied twice");
    } else {
        server->log[server->length++] = id;
        if (position > cluster->length) {
            for (size_t i = 0; i < cluster->length; i++) {
                if (cluster->log[i] >> 32 == client && cluster->log[i] > id) {
                    saw(cluster, CAIRN_SIM_SAW_PASSED);
                }
            }
            cluster->log[cluster->length++] = id;
        }
    }
}

static size_t host_save(void *context, void *state, size_t capacity)
{
    struct server *server = context;
    size_t size = server->length * sizeof(server->log[0]);

    if (size > capacity) {
        cairn_sim_fail(server->cluster, "a server has no room for a snapshot");
        return 0;
    }
    memcpy(state, server->log, size);
    return size;
}

static void host_load(void *context, uint64_t position, const void *state, size_t size)
{
    struct server *server = context;
    struct cairn_sim *cluster = server->cluster;

    cairn_sim_note(cluster, "server %u loads a snapshot at %llu", server->id,
                   (unsigned long long)position);
    if (position > cluster->length || size != position * sizeof(cluster->log[0]) ||
        (size > 0 && memcmp(state, cluster->log, size) != 0)) {
        cairn_sim_fail(cluster, "a server loaded a state that never existed");
        return;
    }
    if (server->replica != NULL && position < server->length) {
        cairn_sim_fail(cluster, "a server went back to an older state");
    }
    server->wrong = false;
    if (server->replica == NULL && position > 0) {
        saw(cluster, CAIRN_SIM_SAW_SNAPSHOT_READ);
    } else if (position > server->length) {
        saw(cluster, CAIRN_SIM_SAW_SNAPSHOT_SENT);
    }
    memcpy(server->log, cluster->log, size);
    server->length = position;
}

/* However often an append is answered, its position stays the same. The history
 * holds only the first answer that the client got. */
static void check_position(struct cairn_sim *cluster, uint64_t command, uint64_t position)
{
    for (size_t i = 0; i < cluster->operation_count; i++) {
        struct operation *operation = &cluster->operations[i];

        if (operation->command != command) {
            continue;
        }
        if (operation->length != 0 && operation->length != position) {
            cairn_sim_fail(cluster, "an append was answered with two positions");
        }
        operation->length = position;
    }
}

static void host_answer(void *context, uint64_t client, uint64_t request, enum cairn_status status,
                        uint64_t position)
{
    struct server *server = context;
    struct cairn_sim *cluster = server->cluster;
    struct event event = {.type = ANSWER,
                          .from = server->id,
                          .client = client,
                          .request = request,
                          .status = status,
                          .position = position};

    if (client == 0 || client > CLIENTS || request == 0 ||
        request > cluster->requests[client - 1]) {
        cairn_sim_fail(cluster, "a server answered a request that nobody made");
        return;
    }
    if (status == CAIRN_DONE) {
        check_position(cluster, command_id(client, request), position);
    }
    if (active(cluster, CAIRN_SIM_LOSS) && one_in(cluster, MESSAGE_LOST)) {
        return;
    }
    cairn_sim_schedule(cluster, event, cluster->now + 1 + below(cluster, NETWORK_DELAY));
}

static uint64_t host_random(void *context)
{
    struct server *server = context;

    return random_next(&server->cluster->random);
}

bool cairn_sim_runs(const struct server *server)
{
    return server->replica != NULL && server->cluster->now >= server->paused_until;
}

static struct cairn_view look(const struct server *server) { return cairn_look(server->replica); }

void cairn_sim_inspect(struct server *server)
{
    struct cairn_sim *cluster = server->cluster;
    struct cairn_view view = look(server);

    if (view.term < server->term) {
        cairn_sim_fail(cluster, "a server went back to an older term");
    }
    if (view.members >> cluster->options.servers != 0 || view.members == 0) {
        cairn_sim_fail(cluster, "a server has impossible members");
    }
    server->term = view.term;
    if (view.version == 0 || view.version > server->version ||
        view.version < server->version_in_use) {
        cairn_sim_fail(cluster, "a server uses an impossible version");
    }
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        const struct server *other = &cluster->servers[i];

        if ((view.members >> i & 1) == 0 || other->replica == NULL) {
            continue;
        }
        if (other->version != server->version) {
            saw(cluster, CAIRN_SIM_SAW_TWO_VERSIONS);
        }
        if (other->version < view.version) {
            cairn_sim_fail(cluster, "a version is in use that a member does not know");
        }
    }
    if (server->wrong && view.agreed > server->wrong_from) {
        cairn_sim_fail(cluster, "a server says that its wrong state was agreed on");
    }
    if (server->version_in_use != 0 && view.version > server->version_in_use) {
        saw(cluster, CAIRN_SIM_SAW_NEW_VERSION);
        cairn_sim_note(cluster, "server %u uses version %u", server->id, view.version);
    }
    server->version_in_use = view.version;
    if (view.damaged == 0 && server->damaged) {
        server->damaged = false;
        server->lost_disk = false;
        saw(cluster, CAIRN_SIM_SAW_REPAIR);
    }
    if (server->members != 0 && server->members != view.members) {
        saw(cluster, CAIRN_SIM_SAW_MEMBERS_CHANGE);
        if (server->leads != 0 && ((view.members >> server->id) & 1) == 0) {
            saw(cluster, CAIRN_SIM_SAW_LEADER_REMOVED);
        }
    }
    server->members = view.members;
    if (!view.leads) {
        server->leads = 0;
        return;
    }
    if (server->leads == view.term) {
        return;
    }
    server->leads = view.term;
    server->leads_since = cluster->now;
    if (cluster->leaders++ > 0) {
        saw(cluster, CAIRN_SIM_SAW_NEW_LEADER);
    }
    if (cluster->now < server->chosen_until) {
        saw(cluster, CAIRN_SIM_SAW_TRANSFER);
    }
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        if (i != server->id && cluster->servers[i].leads != 0) {
            saw(cluster, CAIRN_SIM_SAW_TWO_LEADERS);
        }
    }
    cairn_sim_note(cluster, "server %u leads term %llu", server->id, (unsigned long long)view.term);
    if (view.term == 0 || view.term >= MAX_TERM) {
        cairn_sim_fail(cluster, "a server leads an impossible term");
    } else if (cluster->had_leader[view.term]) {
        cairn_sim_fail(cluster, "a term had two leaders");
    } else {
        cluster->had_leader[view.term] = true;
    }
}

void cairn_sim_replace_disk(struct cairn_sim *cluster, unsigned server)
{
    cairn_sim_disk_replace(cluster->servers[server].disk);
    cluster->servers[server].damaged = true;
    cluster->servers[server].lost_disk = true;
    cairn_sim_note(cluster, "disk of server %u is replaced", server);
}

/* A minority of the disks may be damaged at a time, so that every committed
 * record stays intact somewhere. While members change, that is one disk. */
static void damage(struct server *server)
{
    struct cairn_sim *cluster = server->cluster;
    bool members_change = (cluster->options.faults & CAIRN_SIM_MEMBERSHIP) != 0;
    unsigned allowed = members_change ? 1 : (cluster->options.servers - 1) / 2;
    unsigned damaged = 0;

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        damaged += cluster->servers[i].damaged;
    }
    if (server->damaged || damaged >= allowed) {
        return;
    }
    if (active(cluster, CAIRN_SIM_DISK_LOSS) && !server->is_new &&
        (!active(cluster, CAIRN_SIM_DISK_DAMAGE) || one_in(cluster, 3))) {
        cairn_sim_replace_disk(cluster, server->id);
    } else if (active(cluster, CAIRN_SIM_DISK_DAMAGE) &&
               cairn_sim_disk_damage(server->disk, CAIRN_DAMAGE)) {
        server->damaged = true;
        cairn_sim_note(cluster, "disk of server %u gets damaged", server->id);
    }
}

static uint32_t first_members(const struct cairn_sim *cluster)
{
    unsigned members = cluster->options.members;

    if (members == 0) {
        members = cluster->options.servers;
    }
    return (1u << members) - 1;
}

struct cairn_replica *cairn_sim_open(struct server *server)
{
    struct cairn_sim *cluster = server->cluster;
    const struct cairn_config config = {.server = server->id,
                                        .members = first_members(cluster),
                                        .version = server->version,
                                        .election_timeout = ELECTION,
                                        .heartbeat_interval = HEARTBEAT,
                                        .command_max = cluster->options.command_max,
                                        .state_max = MAX_COMMANDS * sizeof(server->log[0]),
                                        .clients = CLIENTS,
                                        .storage = cluster->storage,
                                        .is_new = server->is_new};
    const struct cairn_host host = {.context = server,
                                    .send = host_send,
                                    .write = host_write,
                                    .sync = host_sync,
                                    .stop = host_stop,
                                    .read = host_read,
                                    .apply = host_apply,
                                    .save = host_save,
                                    .load = host_load,
                                    .answer = host_answer,
                                    .random = host_random};

    server->life++;
    server->length = 0;
    server->wrong = false;
    return cairn_open(&config, &host);
}

static void start(struct server *server)
{
    struct cairn_sim *cluster = server->cluster;

    if (active(cluster, CAIRN_SIM_UPGRADE) && one_in(cluster, 3)) {
        server->version = CAIRN_VERSION;
    }
    if (active(cluster, CAIRN_SIM_DISK_DAMAGE | CAIRN_SIM_DISK_LOSS) && one_in(cluster, 2)) {
        damage(server);
    }
    cairn_sim_note(cluster, "server %u starts", server->id);
    if (server->damaged) {
        saw(cluster, server->lost_disk ? CAIRN_SIM_SAW_LOST_DISK : CAIRN_SIM_SAW_DAMAGE);
        for (unsigned i = 0; i < cluster->options.servers; i++) {
            if (i != server->id && cluster->servers[i].damaged) {
                saw(cluster, CAIRN_SIM_SAW_TWO_DAMAGED);
            }
        }
    }
    if (server->life > 0 && cairn_sim_disk_unsynced(server->disk) > 0) {
        saw(cluster, CAIRN_SIM_SAW_UNSYNCED_RESTART);
    }
    server->members = 0;
    server->version_in_use = 0;
    server->term = 0;
    server->leads = 0;
    server->must_stop = false;
    server->sync_failed = false;
    server->sync_ends_at = 0;
    server->loses_power_at = 0;
    server->replica = cairn_sim_open(server);
    if (server->replica == NULL) {
        cairn_sim_fail(cluster, "cairn_open failed");
    }
}

void cairn_sim_stop(struct server *server, bool power_loss)
{
    struct cairn_sim *cluster = server->cluster;

    if (server->replica == NULL) {
        return;
    }
    cairn_sim_note(cluster, "server %u %s", server->id, power_loss ? "loses power" : "stops");
    cairn_close(server->replica);
    server->replica = NULL;
    server->leads = 0;
    server->starts_at = cluster->now + 1 + below(cluster, one_in(cluster, 3) ? 5 * ELECTION : 10);
    if (power_loss) {
        if (cairn_sim_disk_unsynced(server->disk) > 0) {
            saw(cluster, CAIRN_SIM_SAW_TORN_WRITE);
        }
        cairn_sim_disk_lose_power(server->disk);
    }
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        if (cluster->servers[i].replica != NULL) {
            return;
        }
    }
    saw(cluster, CAIRN_SIM_SAW_ALL_DOWN);
}

static struct server *any_server(struct cairn_sim *cluster)
{
    return &cluster->servers[below(cluster, cluster->options.servers)];
}

/* The leader half of the time, because that is when a fault matters most. */
static struct server *victim(struct cairn_sim *cluster)
{
    struct server *server = any_server(cluster);

    if (one_in(cluster, 2)) {
        for (unsigned i = 0; i < cluster->options.servers; i++) {
            if (cluster->servers[i].leads != 0) {
                server = &cluster->servers[i];
            }
        }
    }
    return server;
}

static void change_links(struct cairn_sim *cluster)
{
    enum { ISOLATE, MUTE, RANDOM, HEAL, SHAPES };
    unsigned one = one_in(cluster, 3) ? victim(cluster)->id : cluster->remote;
    uint64_t shape = below(cluster, SHAPES);

    for (unsigned from = 0; from < cluster->options.servers; from++) {
        for (unsigned to = 0; to < cluster->options.servers; to++) {
            bool cut = false;

            switch (shape) {
            case ISOLATE:
                cut = (from == one) != (to == one);
                break;
            case MUTE:
                cut = from == one;
                break;
            case RANDOM:
                cut = one_in(cluster, 3);
                break;
            default:
                break;
            }
            cluster->cut[from][to] = cut;
        }
    }
    cluster->cut_until = cluster->now + below(cluster, 6 * ELECTION);
    cairn_sim_note(cluster, "links change");
}

/* A random majority stays connected. Any other link may be down for good. */
static void cut_links_for_good(struct cairn_sim *cluster)
{
    unsigned servers = cluster->options.servers;
    uint32_t core = 0;

    while ((unsigned)__builtin_popcount(core) <= servers / 2) {
        core |= 1u << below(cluster, servers);
    }
    for (unsigned from = 0; from < servers; from++) {
        for (unsigned to = 0; to < servers; to++) {
            bool connected = ((core >> from) & 1) != 0 && ((core >> to) & 1) != 0;

            cluster->cut[from][to] = !connected && one_in(cluster, 2);
        }
    }
    cluster->cut_until = UINT64_MAX;
    cairn_sim_note(cluster, "only servers %x stay connected", core);
}

/* Like a flipped bit in memory: the server applied the right commands, but its
 * state is not what they make. */
void cairn_sim_spoil(struct server *server, uint64_t change)
{
    server->log[0] ^= 1 + change;
    server->wrong = true;
    server->wrong_from = server->length;
    saw(server->cluster, CAIRN_SIM_SAW_WRONG_STATE);
    cairn_sim_note(server->cluster, "the state of server %u goes wrong", server->id);
}

/* A majority has to be right, so at most one server is wrong at a time. */
static void spoil_a_state(struct cairn_sim *cluster)
{
    struct server *server = victim(cluster);

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        if (cluster->servers[i].wrong) {
            return;
        }
    }
    if (cairn_sim_runs(server) && server->length > 0) {
        cairn_sim_spoil(server, below(cluster, 1000));
    }
}

static void inject_faults(struct cairn_sim *cluster)
{
    if (active(cluster, CAIRN_SIM_POWER_LOSS) && one_in(cluster, UNCOMMON)) {
        cairn_sim_stop(victim(cluster), true);
    }
    if (active(cluster, CAIRN_SIM_KILL) && one_in(cluster, UNCOMMON)) {
        cairn_sim_stop(victim(cluster), false);
    }
    if (active(cluster, CAIRN_SIM_BLACKOUT) && one_in(cluster, RARE)) {
        for (unsigned i = 0; i < cluster->options.servers; i++) {
            cairn_sim_stop(&cluster->servers[i], true);
        }
    }
    if (active(cluster, CAIRN_SIM_PAUSE) && one_in(cluster, UNCOMMON)) {
        struct server *server = victim(cluster);

        server->paused_until = cluster->now + below(cluster, 6 * ELECTION);
        cairn_sim_note(cluster, "server %u pauses", server->id);
    }
    if (active(cluster, CAIRN_SIM_SLOW_DISK) && one_in(cluster, UNCOMMON)) {
        struct server *server = any_server(cluster);

        server->slow = !server->slow;
    }
    if (active(cluster, CAIRN_SIM_CLOCK_JUMP) && one_in(cluster, UNCOMMON)) {
        any_server(cluster)->clock += below(cluster, 4 * ELECTION);
    }
    if (active(cluster, CAIRN_SIM_DISK_DAMAGE) && one_in(cluster, UNCOMMON)) {
        cairn_sim_disk_remember(any_server(cluster)->disk);
    }
    if (active(cluster, CAIRN_SIM_WRONG_STATE) && one_in(cluster, COMMON)) {
        spoil_a_state(cluster);
    }
    if (active(cluster, CAIRN_SIM_CUT) && cluster->now >= cluster->cut_until &&
        one_in(cluster, COMMON)) {
        change_links(cluster);
    }
}

static void ask_for_other_members(struct server *server, uint32_t members)
{
    struct cairn_sim *cluster = server->cluster;

    members ^= 1u << below(cluster, cluster->options.servers);
    if (one_in(cluster, 4)) {
        members ^= 1u << below(cluster, cluster->options.servers);
    }
    /* The only member could not repair its disk from anybody. */
    if (__builtin_popcount(members) >= (active(cluster, CAIRN_SIM_DISK_DAMAGE) ? 2 : 1)) {
        cairn_sim_note(cluster, "server %u is asked for members %x", server->id, members);
        cairn_change(server->replica, members);
    }
}

/* The operator asks any server that says it leads. */
static void operate(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        struct server *server = &cluster->servers[i];

        if (active(cluster, CAIRN_SIM_SNAPSHOT) && cairn_sim_runs(server) &&
            one_in(cluster, UNCOMMON)) {
            cairn_sim_note(cluster, "server %u is asked for a snapshot", i);
            cairn_compact(server->replica);
        }
        if (!cairn_sim_runs(server) || !look(server).leads) {
            continue;
        }
        if (active(cluster, CAIRN_SIM_TRANSFER) && one_in(cluster, UNCOMMON)) {
            unsigned to = any_server(cluster)->id;

            cairn_sim_note(cluster, "server %u is asked to hand over to %u", i, to);
            cluster->servers[to].chosen_until = to == i ? 0 : cluster->now + ELECTION;
            cairn_transfer(server->replica, to);
        }
        /* A new leader must not agree yet. */
        if (active(cluster, CAIRN_SIM_MEMBERSHIP) &&
            one_in(cluster, cluster->now < server->leads_since + 10 ? 4 : COMMON)) {
            ask_for_other_members(server, look(server).members);
        }
        cairn_sim_inspect(server);
    }
}

/* Several of them may be one client with several requests open. */
static uint64_t client_id(const struct cairn_sim *cluster, const struct client *client)
{
    unsigned together = cluster->options.open_requests == 0 ? 1 : cluster->options.open_requests;

    return (uint64_t)(client - cluster->clients) / together + 1;
}

static uint64_t first_open(const struct cairn_sim *cluster, uint64_t id)
{
    uint64_t first = cluster->requests[id - 1] + 1;

    for (unsigned i = 0; i < CLIENTS; i++) {
        const struct client *client = &cluster->clients[i];

        if (client->busy && client_id(cluster, client) == id && client->request < first) {
            first = client->request;
        }
    }
    return first;
}

static void send_request(struct cairn_sim *cluster, struct client *client)
{
    uint8_t command[MAX_COMMAND];
    struct event event = {.type = REQUEST,
                          .to = client->server,
                          .client = client_id(cluster, client),
                          .request = client->request,
                          .first_open = first_open(cluster, client_id(cluster, client))};

    if (active(cluster, CAIRN_SIM_LOSS) && one_in(cluster, MESSAGE_LOST)) {
        return;
    }
    if (cluster->operations[client->operation].command != 0) {
        event.size = make_command(cluster, event.client, event.request, command);
        event.data = copy_of(command, event.size);
    }
    cairn_sim_schedule(cluster, event, cluster->now + 1 + below(cluster, NETWORK_DELAY));
}

void cairn_sim_begin(struct cairn_sim *cluster, struct client *client, bool append)
{
    struct operation *operation;

    if (cluster->operation_count == MAX_OPERATIONS) {
        return;
    }
    client->busy = true;
    client->answered = false;
    client->operation = cluster->operation_count++;
    client->request = ++cluster->requests[client_id(cluster, client) - 1];
    client->appends += append;
    client->retries_at = cluster->now + ELECTION / 2 + below(cluster, ELECTION);
    operation = &cluster->operations[client->operation];
    operation->call = ++cluster->steps;
    operation->command = append ? command_id(client_id(cluster, client), client->request) : 0;
    send_request(cluster, client);
}

static void run_client(struct cairn_sim *cluster, struct client *client)
{
    uint64_t id = client_id(cluster, client);

    if (client->busy) {
        if (!client->silent && cluster->now >= client->retries_at) {
            client->retries_at = cluster->now + ELECTION / 2 + below(cluster, ELECTION);
            client->server = any_server(cluster)->id;
            send_request(cluster, client);
        }
    } else if (cluster->clients_work && cluster->now >= client->idle_until &&
               cluster->requests[id - 1] + 1 - first_open(cluster, id) < CAIRN_OPEN_REQUESTS &&
               cluster->operation_count + 2 * CLIENTS < MAX_OPERATIONS) {
        cairn_sim_begin(cluster, client,
                        client->appends + 2 < MAX_COMMANDS / CLIENTS && one_in(cluster, 2));
    }
}

static void receive_answer(struct cairn_sim *cluster, const struct event *event)
{
    struct client *client = NULL;
    struct operation *operation;

    for (unsigned i = 0; i < CLIENTS; i++) {
        if (cluster->clients[i].busy && cluster->clients[i].request == event->request &&
            client_id(cluster, &cluster->clients[i]) == event->client) {
            client = &cluster->clients[i];
        }
    }
    if (client == NULL) {
        return;
    }
    client->answered = true;
    if (event->status != CAIRN_DONE) {
        if (client->retries_at > cluster->now + NETWORK_DELAY) {
            client->retries_at = cluster->now + 1 + below(cluster, NETWORK_DELAY);
        }
        return;
    }
    if (client->deaf) {
        client->silent = true;
        cairn_sim_note(cluster, "client %llu misses its answer", (unsigned long long)event->client);
        return;
    }
    cairn_sim_note(cluster, "request %llu.%llu is done at %llu", (unsigned long long)event->client,
                   (unsigned long long)event->request, (unsigned long long)event->position);
    operation = &cluster->operations[client->operation];
    operation->end = ++cluster->steps;
    operation->length = event->position;
    client->busy = false;
    client->idle_until = cluster->now + below(cluster, one_in(cluster, 4) ? 300 : 20);
}

static void finish_sync(struct server *server, const struct event *event)
{
    struct cairn_sim *cluster = server->cluster;
    bool succeeds = !server->next_sync_fails &&
                    (!active(cluster, CAIRN_SIM_FAILED_SYNC) || !one_in(cluster, SYNC_FAILS));

    if (event->life != server->life) {
        return;
    }
    server->next_sync_fails = false;
    if (!succeeds) {
        server->sync_failed = true;
        saw(cluster, CAIRN_SIM_SAW_FAILED_SYNC);
        cairn_sim_note(cluster, "server %u fails to sync", server->id);
    }
    cairn_sim_disk_sync(server->disk, event->writes, succeeds);
    if (succeeds) {
        server->is_new = false;
    }
    cairn_synced(server->replica, event->ticket, succeeds);
}

static void hold(struct cairn_sim *cluster, struct event *event)
{
    cluster->held = realloc(cluster->held, (cluster->held_count + 1) * sizeof(cluster->held[0]));
    if (cluster->held == NULL) {
        abort();
    }
    cluster->held[cluster->held_count++] = *event;
    event->data = NULL;
}

static void handle_event(struct cairn_sim *cluster, struct event *event)
{
    struct server *server = &cluster->servers[event->to];

    if (event->type == ANSWER) {
        if (!cluster->disconnected[event->from]) {
            receive_answer(cluster, event);
        }
        return;
    }
    if (event->type == MESSAGE && cluster->holds[event->from][event->to]) {
        hold(cluster, event);
        return;
    }
    if (server->replica == NULL ||
        (event->type == MESSAGE &&
         (cluster->cut[event->from][event->to] || cluster->down[event->from][event->to] ||
          cluster->disconnected[event->from])) ||
        (event->type != SYNC_DONE && cluster->disconnected[event->to])) {
        return;
    }
    if (!cairn_sim_runs(server)) {
        if (event->type == SYNC_DONE && server->sync_ends_at < server->paused_until) {
            server->sync_ends_at = server->paused_until;
        }
        cairn_sim_schedule(cluster, *event, server->paused_until);
        event->data = NULL;
        return;
    }
    if (event->type == MESSAGE) {
        if (event->bad) {
            saw(cluster, CAIRN_SIM_SAW_BAD_MESSAGE);
        }
        if (cluster->now > event->sent + ELECTION) {
            saw(cluster, CAIRN_SIM_SAW_LATE_MESSAGE);
        }
        cairn_receive(server->replica, event->from, event->data, event->size);
    } else if (event->type == SYNC_DONE) {
        finish_sync(server, event);
    } else if (event->data != NULL) {
        if (is_applied(cluster, command_id(event->client, event->request))) {
            saw(cluster, CAIRN_SIM_SAW_RETRY);
        }
        cairn_append(server->replica, event->client, event->request, event->first_open, event->data,
                     event->size);
    } else {
        cairn_read(server->replica, event->client, event->request);
    }
    cairn_sim_inspect(server);
}

static void run_server(struct server *server)
{
    struct cairn_sim *cluster = server->cluster;
    bool power_fails = server->loses_power_at != 0 && cluster->now >= server->loses_power_at;

    if (!server->clock_stopped) {
        server->clock += active(cluster, CAIRN_SIM_CLOCK_JUMP) && one_in(cluster, 20) ? 2 : 1;
    }
    if (active(cluster, CAIRN_SIM_POWER_LOSS) && power_fails) {
        cairn_sim_stop(server, true);
    } else if (server->must_stop) {
        cairn_sim_stop(server, false);
    }
    if (server->replica == NULL && cluster->now >= server->starts_at) {
        start(server);
    }
    if (cairn_sim_disk_written(server->disk) > cluster->storage) {
        saw(cluster, CAIRN_SIM_SAW_SPACE_REUSED);
    }
    if (cluster->error == NULL && cairn_sim_runs(server) && !server->clock_stopped) {
        cairn_tick(server->replica, server->clock);
        cairn_sim_inspect(server);
    }
}

void cairn_sim_tick(struct cairn_sim *cluster)
{
    cluster->now++;
    inject_faults(cluster);
    operate(cluster);
    if (cluster->now >= cluster->cut_until) {
        memset(cluster->cut, 0, sizeof(cluster->cut));
    }
    while (cluster->error == NULL && cluster->event_count > 0 &&
           cluster->events[0].time <= cluster->now) {
        struct event event = pop_event(cluster);

        handle_event(cluster, &event);
        free(event.data);
    }
    for (unsigned i = 0; cluster->error == NULL && i < cluster->options.servers; i++) {
        run_server(&cluster->servers[i]);
    }
    for (unsigned i = 0; i < CLIENTS; i++) {
        run_client(cluster, &cluster->clients[i]);
    }
}

void cairn_sim_run_for(struct cairn_sim *cluster, uint64_t ticks)
{
    for (uint64_t i = 0; cluster->error == NULL && i < ticks; i++) {
        cairn_sim_tick(cluster);
    }
}

static bool requests_are_done(const struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < CLIENTS; i++) {
        if (cluster->clients[i].busy) {
            return false;
        }
    }
    return true;
}

bool cairn_sim_members_are(const struct cairn_sim *cluster, uint32_t members)
{
    bool led = false;

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        const struct server *server = &cluster->servers[i];

        if (((members >> i) & 1) == 0) {
            continue;
        }
        if (!cairn_sim_runs(server) || look(server).members != members) {
            return false;
        }
        led |= look(server).leads != 0;
    }
    return led;
}

static uint32_t members_of_leader(const struct cairn_sim *cluster)
{
    uint32_t members = 0;
    uint64_t term = 0;

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        const struct server *server = &cluster->servers[i];

        if (server->replica != NULL && look(server).leads && look(server).term > term) {
            term = look(server).term;
            members = look(server).members;
        }
    }
    return members;
}

static bool members_agree(const struct cairn_sim *cluster)
{
    uint32_t members = cluster->members != 0 ? cluster->members : members_of_leader(cluster);

    for (unsigned i = 0; i < cluster->options.servers; i++) {
        const struct server *server = &cluster->servers[i];

        if (((members >> i) & 1) != 0 && (server->damaged || server->length != cluster->length)) {
            return false;
        }
    }
    return members != 0 && cairn_sim_members_are(cluster, members);
}

static void append_from_every_client(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < CLIENTS; i++) {
        cairn_sim_begin(cluster, &cluster->clients[i], true);
    }
}

void cairn_sim_expect_progress(struct cairn_sim *cluster)
{
    uint64_t end = cluster->now + RECOVERY;

    while (cluster->error == NULL && !requests_are_done(cluster) && cluster->now < end) {
        cairn_sim_tick(cluster);
    }
    if (!requests_are_done(cluster)) {
        cairn_sim_fail(cluster, "a connected majority makes no progress");
    }
}

/* A majority hears the leader, so no other server can win an election. */
static void expect_stable_leader(struct cairn_sim *cluster)
{
    uint64_t leaders;

    cairn_sim_run_for(cluster, LEADER_SETTLES);
    leaders = cluster->leaders;
    cairn_sim_run_for(cluster, LEADER_STAYS);
    if (cluster->leaders != leaders) {
        cairn_sim_fail(cluster, "a leader lost its place although a majority followed it");
    }
}

static void expect_agreement(struct cairn_sim *cluster)
{
    uint64_t end = cluster->now + RECOVERY;

    while (cluster->error == NULL && cluster->now < end &&
           !(requests_are_done(cluster) && members_agree(cluster))) {
        cairn_sim_tick(cluster);
    }
    if (!requests_are_done(cluster) || !members_agree(cluster)) {
        cairn_sim_fail(cluster, "the cluster did not recover after the faults ended");
    }
}

static void end_faults(struct cairn_sim *cluster)
{
    cairn_sim_note(cluster, "faults end");
    for (unsigned i = 0; i < CLIENTS; i++) {
        cluster->clients[i].silent = false;
        cluster->clients[i].deaf = false;
    }
    cluster->faults = 0;
    cluster->cut_until = 0;
    memset(cluster->down, 0, sizeof(cluster->down));
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        cluster->disconnected[i] = false;
        cluster->servers[i].clock_stopped = false;
        cluster->servers[i].always_slow = false;
        cluster->servers[i].paused_until = 0;
        cluster->servers[i].starts_at = 0;
    }
    if (cluster->holding) {
        cairn_sim_release(cluster);
    }
}

static void check_history(struct cairn_sim *cluster)
{
    const char *error = cairn_sim_history_check(cluster->operations, cluster->operation_count,
                                                cluster->log, cluster->length);

    if (error != NULL) {
        cairn_sim_fail(cluster, error);
    }
}

static void set_up(struct cairn_sim *cluster, const struct cairn_sim_options *options,
                   uint64_t seed, FILE *output)
{
    cluster->options = *options;
    if (cluster->options.command_max == 0) {
        cluster->options.command_max = 256;
    }
    cluster->output = output;
    cluster->seed = seed;
    cluster->random.state = seed;
    cluster->trace = 0xcbf29ce484222325u;
    cluster->faults = options->faults;
    if (options->faults == CAIRN_SIM_MIXED_FAULTS) {
        /* All of them at once would leave no time to do any work. */
        cluster->faults &= (unsigned)random_next(&cluster->random);
        cluster->faults |= 1u << below(cluster, 15);
    }
    cluster->members = active(cluster, CAIRN_SIM_MEMBERSHIP) ? 0 : first_members(cluster);
    cluster->storage = CAIRN_STORAGE_MIN(cluster->options.command_max,
                                         MAX_COMMANDS * sizeof(cluster->log[0]), CLIENTS);
    if (!active(cluster, CAIRN_SIM_SMALL_DISK)) {
        cluster->storage *= 2;
        cluster->storage = cluster->storage > LARGE_DISK ? cluster->storage : LARGE_DISK;
    }
    cluster->delay = one_in(cluster, 2) ? ELECTION : NETWORK_DELAY;
    for (unsigned i = 0; i < options->servers; i++) {
        struct server *server = &cluster->servers[i];

        server->cluster = cluster;
        server->id = i;
        server->disk = cairn_sim_disk_new(cluster->storage, &cluster->random);
        server->slow = one_in(cluster, 2);
        server->is_new = true;
        server->version = options->version == 0 ? CAIRN_VERSION : options->version;
    }
    cluster->flaky = any_server(cluster)->id;
    cluster->remote = any_server(cluster)->id;
    for (unsigned i = 0; i < CLIENTS; i++) {
        cluster->clients[i].server = any_server(cluster)->id;
    }
}

static void tear_down(struct cairn_sim *cluster)
{
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        if (cluster->servers[i].replica != NULL) {
            cairn_close(cluster->servers[i].replica);
        }
        cairn_sim_disk_free(cluster->servers[i].disk);
    }
    while (cluster->event_count > 0) {
        free(cluster->events[--cluster->event_count].data);
    }
    while (cluster->held_count > 0) {
        free(cluster->held[--cluster->held_count].data);
    }
    free(cluster->held);
    free(cluster->events);
    free(cluster);
}

struct cairn_sim *cairn_sim_new(const struct cairn_sim_options *options, uint64_t seed, FILE *log)
{
    struct cairn_sim *cluster = calloc(1, sizeof(*cluster));

    if (cluster == NULL || options->servers > MAX_SERVERS || options->command_size > MAX_COMMAND ||
        options->command_max > MAX_COMMAND) {
        abort();
    }
    set_up(cluster, options, seed, log);
    return cluster;
}

void cairn_sim_run_faults(struct cairn_sim *cluster)
{
    cluster->clients_work = true;
    cairn_sim_run_for(cluster,
                      active(cluster, CAIRN_SIM_SMALL_DISK) ? FAULTS_LAST_SMALL_DISK : FAULTS_LAST);
    cluster->clients_work = false;
}

void cairn_sim_recover(struct cairn_sim *cluster)
{
    end_faults(cluster);
    if ((cluster->options.faults & CAIRN_SIM_PARTIAL_CUT) != 0) {
        cut_links_for_good(cluster);
        cairn_sim_expect_progress(cluster);
        expect_stable_leader(cluster);
        append_from_every_client(cluster);
        cairn_sim_expect_progress(cluster);
        cluster->cut_until = 0;
    }
    expect_agreement(cluster);
    if ((cluster->options.faults & CAIRN_SIM_WRONG_STATE) != 0) {
        cairn_sim_expect_right_states(cluster);
    }
    append_from_every_client(cluster);
    expect_agreement(cluster);
    for (unsigned i = 0; i < cluster->options.servers; i++) {
        cairn_sim_expect(cluster, cairn_sim_state_is_right(cluster, i),
                         "a server kept a wrong state");
    }
}

struct cairn_sim_result cairn_sim_finish(struct cairn_sim *cluster)
{
    struct cairn_sim_result result;

    check_history(cluster);
    result.error = cluster->error;
    result.trace = cluster->trace;
    result.seen = cluster->seen;
    tear_down(cluster);
    return result;
}

bool cairn_sim_saw(const struct cairn_sim *cluster, unsigned situations)
{
    return (cluster->seen & situations) == situations;
}

const char *cairn_sim_situation(unsigned bit)
{
    static const char *const names[CAIRN_SIM_SITUATIONS] = {
        "a second leader",
        "an old leader that did not know of the new one",
        "a retry of an append that was applied",
        "a message that came very late",
        "a message that came changed or cut short",
        "a power failure before a sync was over",
        "a restart from writes that were never synced",
        "a failed sync",
        "a moment without any running server",
        "a snapshot sent to another server",
        "a start from a snapshot",
        "a change of members",
        "the removal of a leader",
        "a start from a damaged disk",
        "two bad disks at a time",
        "a start from an empty disk",
        "a repair",
        "storage written more than once over",
        "a hand-over to the chosen server",
        "a server with a wrong state",
        "a server that stopped because its state was wrong",
        "a request that took effect before an older one of its client",
        "two versions at a time",
        "a change of the version in use",
    };

    return bit < CAIRN_SIM_SITUATIONS ? names[bit] : "?";
}

uint64_t cairn_sim_messages(const struct cairn_sim *cluster) { return cluster->messages; }

void cairn_sim_expect(struct cairn_sim *cluster, bool condition, const char *otherwise)
{
    if (!condition) {
        cairn_sim_fail(cluster, otherwise);
    }
}

unsigned cairn_sim_servers(const struct cairn_sim *cluster) { return cluster->options.servers; }
