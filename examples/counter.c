/* SPDX-License-Identifier: Apache-2.0 */

/* Three servers keep one number. Each command adds to it. They run in one process and hand
 * messages to each other in memory, but each has a real file as its storage. In the middle, the
 * file of one server gets damaged, and the others repair it. */

#include "cairn/replica.h"

#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { SERVERS = 3, CLIENTS = 1, STORAGE = 1 << 20 };

/* [server] */
struct server {
    struct cairn_replica *replica;
    uint32_t id;
    int file;
    bool must_sync;
    uint64_t ticket;
    int64_t total; /* the state that all servers have in common */
};
/* [end] */

struct message {
    struct message *next;
    uint32_t from;
    uint32_t to;
    size_t size;
    uint8_t data[];
};

static struct server servers[SERVERS];
static struct message *first, **last = &first;
static uint64_t now;

static struct {
    uint64_t request;
    bool answered;
    enum cairn_status status;
} client;

static void fail(const char *what)
{
    perror(what);
    exit(1);
}

/* [io] */
static void host_send(void *context, uint32_t to, const void *data, size_t size)
{
    const struct server *server = context;
    struct message *message = malloc(sizeof(*message) + size);

    if (message == NULL) {
        return; /* the network may lose messages */
    }
    *message = (struct message){.from = server->id, .to = to, .size = size};
    memcpy(message->data, data, size);
    *last = message;
    last = &message->next;
}

static void host_write(void *context, uint64_t offset, const void *data, size_t size)
{
    const struct server *server = context;

    if (pwrite(server->file, data, size, (off_t)offset) != (ssize_t)size) {
        fail("write");
    }
}

static void host_read(void *context, uint64_t offset, void *data, size_t size)
{
    const struct server *server = context;

    memset(data, 0, size); /* storage that was never written reads as zero */
    if (pread(server->file, data, size, (off_t)offset) < 0) {
        fail("read");
    }
}

static void host_sync(void *context, uint64_t ticket)
{
    struct server *server = context;

    server->must_sync = true; /* the main loop does it, and then calls cairn_synced */
    server->ticket = ticket;
}
/* [end] */

/* [state] */
static void host_apply(void *context, uint64_t position, uint64_t from, uint64_t request,
                       const void *command, size_t size)
{
    struct server *server = context;
    int64_t amount;

    (void)position, (void)from, (void)request;
    if (size == sizeof(amount)) {
        memcpy(&amount, command, sizeof(amount));
        server->total += amount;
    }
}

static size_t host_save(void *context, void *state, size_t capacity)
{
    const struct server *server = context;

    (void)capacity;
    memcpy(state, &server->total, sizeof(server->total));
    return sizeof(server->total);
}

static void host_load(void *context, uint64_t position, const void *state, size_t size)
{
    struct server *server = context;

    (void)position;
    server->total = 0;
    if (size == sizeof(server->total)) {
        memcpy(&server->total, state, sizeof(server->total));
    }
}
/* [end] */

static void host_answer(void *context, uint64_t from, uint64_t request, enum cairn_status status,
                        uint64_t position)
{
    (void)context, (void)from, (void)position;
    if (request == client.request) {
        client.answered = true;
        client.status = status;
    }
}

static void host_stop(void *context)
{
    fprintf(stderr, "server %u cannot go on\n", ((const struct server *)context)->id);
    exit(1);
}

/* [random] */
static uint64_t host_random(void *context)
{
    static int source = -1;
    uint64_t number;

    (void)context;
    if (source < 0) {
        source = open("/dev/urandom", O_RDONLY);
    }
    if (read(source, &number, sizeof(number)) != sizeof(number)) {
        fail("/dev/urandom");
    }
    return number;
}
/* [end] */

/* [open] */
static void open_server(struct server *server, bool is_new)
{
    const struct cairn_config config = {.server = server->id,
                                        .members = (1u << SERVERS) - 1,
                                        .version = CAIRN_VERSION,
                                        .election_timeout = 300,
                                        .heartbeat_interval = 50,
                                        .command_max = sizeof(int64_t),
                                        .state_max = sizeof(int64_t),
                                        .clients = CLIENTS,
                                        .storage = STORAGE,
                                        .is_new = is_new};
    const struct cairn_host host = {.context = server,
                                    .send = host_send,
                                    .write = host_write,
                                    .sync = host_sync,
                                    .read = host_read,
                                    .stop = host_stop,
                                    .apply = host_apply,
                                    .save = host_save,
                                    .load = host_load,
                                    .answer = host_answer,
                                    .random = host_random};

    server->replica = cairn_open(&config, &host);
    if (server->replica == NULL) {
        fprintf(stderr, "server %u does not open\n", server->id);
        exit(1);
    }
}
/* [end] */

/* [loop] */
static void step(void)
{
    struct message *message = first;

    now++; /* one millisecond; a real program takes it from a clock that never goes back */
    first = NULL;
    last = &first;
    while (message != NULL) {
        struct message *next = message->next;

        if (servers[message->to].replica != NULL) {
            cairn_receive(servers[message->to].replica, message->from, message->data,
                          message->size);
        }
        free(message);
        message = next;
    }
    for (unsigned i = 0; i < SERVERS; i++) {
        struct server *server = &servers[i];

        if (server->replica == NULL) {
            continue;
        }
        cairn_tick(server->replica, now);
        if (server->must_sync) {
            server->must_sync = false;
            cairn_synced(server->replica, server->ticket, fsync(server->file) == 0);
        }
    }
}
/* [end] */

/* [client] */
static void ask(const int64_t *amount) /* NULL to read */
{
    static unsigned target;
    uint64_t retry_at = 0;

    client.request++;
    for (client.answered = false; !client.answered || client.status != CAIRN_DONE; step()) {
        struct cairn_replica *replica = servers[target].replica;

        if (client.answered || now >= retry_at) {
            if (retry_at > 0 || replica == NULL) {
                target = (target + 1) % SERVERS; /* that one does not lead, or is down */
                replica = servers[target].replica;
            }
            client.answered = false;
            retry_at = now + 500;
            if (replica != NULL && amount != NULL) {
                cairn_append(replica, 1, client.request, client.request, amount, sizeof(*amount));
            } else if (replica != NULL) {
                cairn_read(replica, 1, client.request);
            }
        }
    }
}
/* [end] */

static void damage(const struct server *server)
{
    uint8_t bytes[CAIRN_DAMAGE];
    off_t end = lseek(server->file, 0, SEEK_END);
    off_t start = end > CAIRN_DAMAGE ? end - CAIRN_DAMAGE : 0;

    memset(bytes, 0xa5, sizeof(bytes));
    if (pwrite(server->file, bytes, (size_t)(end - start), start) != end - start) {
        fail("damage");
    }
}

int main(int argc, char **argv)
{
    char path[4096];
    const char *directory = argc > 1 ? argv[1] : ".";

    for (uint32_t i = 0; i < SERVERS; i++) {
        snprintf(path, sizeof(path), "%s/counter-%u.data", directory, i);
        servers[i].id = i;
        servers[i].file = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
        if (servers[i].file < 0) {
            fail(path);
        }
        open_server(&servers[i], true);
    }
    for (int64_t amount = 1; amount <= 100; amount++) {
        ask(&amount);
    }
    printf("added 1 to 100\n");

    cairn_close(servers[2].replica);
    servers[2].replica = NULL;
    damage(&servers[2]);
    printf("server 2 is down, and %d bytes of its file are damaged\n", CAIRN_DAMAGE);
    for (int64_t amount = 101; amount <= 200; amount++) {
        ask(&amount);
    }
    printf("added 101 to 200 without it\n");

    open_server(&servers[2], false);
    if (cairn_look(servers[2].replica).damaged == 0) {
        fprintf(stderr, "server 2 did not notice the damage\n");
        return 1;
    }
    printf("server 2 is back and has found the damage\n");
    while (cairn_look(servers[2].replica).damaged > 0 || servers[2].total != 20100) {
        step();
    }
    ask(NULL);
    for (unsigned i = 0; i < SERVERS; i++) {
        printf("server %u has %lld\n", i, (long long)servers[i].total);
        cairn_close(servers[i].replica);
        close(servers[i].file);
    }
    return 0;
}
