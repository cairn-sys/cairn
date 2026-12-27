/* SPDX-License-Identifier: Apache-2.0 */
#include "runner.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

/* Seeds that one process runs. Enough to make the cost of a fork small. */
enum { CHUNK = 25 };

/* With fewer seeds a rare situation may be missing by chance. */
enum { ENOUGH_SEEDS = 100 };

/* Written by a worker, read by the parent once the worker is gone. */
struct slot {
    uint64_t seed; /* the one running now */
    bool failed;
    char error[128];
    unsigned seen; /* situations that occurred in these runs */
};

struct worker {
    pid_t pid; /* 0 if the place is free */
    size_t test;
};

struct progress {
    uint64_t next_seed;
    unsigned running;
    unsigned seen;
    struct runner_result result;
};

struct runner {
    const struct test *const *tests;
    size_t count;
    struct runner_options options;
    struct slot *slots; /* shared with the workers, one for each */
    struct worker *workers;
    struct progress *progress;
};

static void die(const char *what)
{
    perror(what);
    exit(2);
}

static bool check_seed(const struct test *test, uint64_t seed, bool twice, struct slot *slot)
{
    struct cairn_sim_result result = test_run(test, seed, NULL);

    if (result.error == NULL && twice && test_run(test, seed, NULL).trace != result.trace) {
        result.error = "the same seed gave two different runs";
    }
    slot->seen |= result.seen;
    if (result.error != NULL) {
        snprintf(slot->error, sizeof(slot->error), "%s", result.error);
        slot->failed = true;
    }
    return result.error == NULL;
}

static void work(const struct runner *runner, const struct test *test, uint64_t first, uint64_t end,
                 struct slot *slot)
{
    for (uint64_t seed = first; seed < end; seed++) {
        slot->seed = seed;
        alarm(runner->options.time_limit);
        if (!check_seed(test, seed, seed == runner->options.first_seed, slot)) {
            break;
        }
    }
    exit(0);
}

static uint64_t last_seed(const struct runner *runner, const struct progress *progress)
{
    uint64_t end = runner->options.first_seed + runner->options.seeds;

    /* Only seeds below a failure can still change the result. */
    return progress->result.failed ? progress->result.seed : end;
}

static bool is_done(const struct runner *runner, const struct progress *progress)
{
    return progress->running == 0 && progress->next_seed >= last_seed(runner, progress);
}

/* A test that never gets into the situation it is about proves nothing. */
static void check_situation(const struct runner *runner, size_t test)
{
    struct progress *progress = &runner->progress[test];
    struct runner_result *result = &progress->result;
    unsigned missing = runner->tests[test]->situation & ~progress->seen;

    if (result->failed || missing == 0 || runner->options.seeds < ENOUGH_SEEDS) {
        return;
    }
    result->failed = true;
    result->unreached = true;
    snprintf(result->error, sizeof(result->error), "no run had %s",
             cairn_sim_situation((unsigned)__builtin_ctz(missing)));
}

/* Starts a worker for the first test that has seeds left. */
static bool start_worker(struct runner *runner, size_t place)
{
    for (size_t i = 0; i < runner->count; i++) {
        struct progress *progress = &runner->progress[i];
        uint64_t first = progress->next_seed;
        uint64_t end = last_seed(runner, progress);
        pid_t pid;

        if (first >= end) {
            continue;
        }
        if (end - first > CHUNK) {
            end = first + CHUNK;
        }
        memset(&runner->slots[place], 0, sizeof(runner->slots[place]));
        runner->slots[place].seed = first;
        fflush(stdout);
        pid = fork();
        if (pid < 0) {
            die("fork");
        }
        if (pid == 0) {
            work(runner, runner->tests[i], first, end, &runner->slots[place]);
        }
        runner->workers[place] = (struct worker){pid, i};
        progress->next_seed = end;
        progress->running++;
        return true;
    }
    return false;
}

static void collect(struct runner *runner, size_t place, int status)
{
    struct slot *slot = &runner->slots[place];
    struct progress *progress = &runner->progress[runner->workers[place].test];
    struct runner_result *result = &progress->result;

    runner->workers[place].pid = 0;
    progress->running--;
    progress->seen |= slot->seen;
    if (WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM) {
        slot->failed = true;
        snprintf(slot->error, sizeof(slot->error), "it does not end");
    } else if (WIFSIGNALED(status)) {
        slot->failed = true;
        snprintf(slot->error, sizeof(slot->error), "it crashes with signal %d", WTERMSIG(status));
    } else if (WEXITSTATUS(status) != 0) {
        slot->failed = true;
        snprintf(slot->error, sizeof(slot->error), "it exits with status %d", WEXITSTATUS(status));
    }
    if (slot->failed && (!result->failed || slot->seed < result->seed)) {
        result->failed = true;
        result->seed = slot->seed;
        memcpy(result->error, slot->error, sizeof(result->error));
    }
}

static void wait_for_worker(struct runner *runner)
{
    int status;
    pid_t pid;

    do {
        pid = waitpid(-1, &status, 0);
    } while (pid < 0 && errno == EINTR);
    if (pid < 0) {
        die("waitpid");
    }
    for (size_t place = 0; place < runner->options.jobs; place++) {
        if (runner->workers[place].pid == pid) {
            collect(runner, place, status);
        }
    }
}

static void *allocate(size_t count, size_t size)
{
    void *memory = calloc(count + 1, size);

    if (memory == NULL) {
        die("calloc");
    }
    return memory;
}

void runner_run(const struct test *const *tests, size_t count, const struct runner_options *options,
                runner_report report, void *context)
{
    struct runner runner = {.tests = tests, .count = count, .options = *options};
    size_t shared = options->jobs * sizeof(runner.slots[0]);
    size_t reported = 0;

    runner.slots = mmap(NULL, shared, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (runner.slots == MAP_FAILED) {
        die("mmap");
    }
    runner.workers = allocate(options->jobs, sizeof(runner.workers[0]));
    runner.progress = allocate(count, sizeof(runner.progress[0]));
    for (size_t i = 0; i < count; i++) {
        runner.progress[i].next_seed = options->first_seed;
    }
    while (reported < count) {
        for (size_t place = 0; place < options->jobs; place++) {
            if (runner.workers[place].pid == 0 && !start_worker(&runner, place)) {
                break;
            }
        }
        while (reported < count && is_done(&runner, &runner.progress[reported])) {
            check_situation(&runner, reported);
            report(context, reported, &runner.progress[reported].result);
            reported++;
        }
        if (reported < count) {
            wait_for_worker(&runner);
        }
    }
    munmap(runner.slots, shared);
    free(runner.workers);
    free(runner.progress);
}
