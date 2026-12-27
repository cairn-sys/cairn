/* SPDX-License-Identifier: Apache-2.0 */
#include "runner.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const struct suite *const suites[] = {
    &interface_suite,  &log_suite,    &quorum_suite,    &election_suite,   &replication_suite,
    &session_suite,    &read_suite,   &message_suite,   &durability_suite, &snapshot_suite,
    &membership_suite, &damage_suite, &disk_loss_suite, &space_suite,      &state_suite,
    &version_suite,    &mixed_suite,
};

enum { MAX_TESTS = 256, MAX_NAME = 128 };

struct selection {
    const char *program;
    const struct test *tests[MAX_TESTS];
    char names[MAX_TESTS][MAX_NAME];
    size_t count;
    size_t failed;
};

static void usage(const char *program)
{
    fprintf(stderr,
            "usage: %s [-l] [-v] [-j jobs] [-n seeds] [-s first-seed] [-t seconds] [filter]\n"
            "  -l  list the tests\n"
            "  -v  print every event, in one process\n"
            "  -t  time limit for one seed, 0 for none\n",
            program);
    exit(2);
}

static uint64_t parse_number(const char *program, const char *text, uint64_t min, uint64_t max)
{
    char *end;
    unsigned long long number = strtoull(text, &end, 10);

    if (*text < '0' || *text > '9' || *end != '\0' || number < min || number > max) {
        usage(program);
    }
    return number;
}

static unsigned processors(void)
{
    long count = sysconf(_SC_NPROCESSORS_ONLN);

    return count > 0 ? (unsigned)count : 1;
}

static void select_tests(struct selection *selection, const char *filter)
{
    for (size_t i = 0; i < sizeof(suites) / sizeof(suites[0]); i++) {
        for (size_t j = 0; j < suites[i]->count; j++) {
            char *name = selection->names[selection->count];

            snprintf(name, MAX_NAME, "%s/%s", suites[i]->name, suites[i]->tests[j].name);
            if (strstr(name, filter) != NULL) {
                selection->tests[selection->count++] = &suites[i]->tests[j];
            }
            if (selection->count == MAX_TESTS) {
                fprintf(stderr, "too many tests\n");
                exit(2);
            }
        }
    }
}

static void report(void *context, size_t test, const struct runner_result *result)
{
    struct selection *selection = context;
    const char *name = selection->names[test];

    if (!result->failed) {
        printf("ok - %s\n", name);
        return;
    }
    selection->failed++;
    printf("not ok - %s: %s\n", name, result->error);
    if (!result->unreached) {
        printf("  %s -v -n 1 -s %llu %s\n", selection->program, (unsigned long long)result->seed,
               name);
    }
}

static int print_events(const struct selection *selection, const struct runner_options *options)
{
    int failed = selection->count == 0;

    for (size_t i = 0; i < selection->count; i++) {
        for (uint64_t j = 0; j < options->seeds; j++) {
            printf("%s, seed %llu\n", selection->names[i],
                   (unsigned long long)(options->first_seed + j));
            if (test_run(selection->tests[i], options->first_seed + j, stdout).error != NULL) {
                failed = 1;
            }
        }
    }
    return failed;
}

int main(int argc, char **argv)
{
    static struct selection selection;
    struct runner_options options = {
        .jobs = processors(), .time_limit = 60, .first_seed = 1, .seeds = 100};
    bool list = false;
    bool verbose = false;
    int option;

    selection.program = argv[0];
    while ((option = getopt(argc, argv, "lvj:n:s:t:")) != -1) {
        switch (option) {
        case 'l':
            list = true;
            break;
        case 'v':
            verbose = true;
            break;
        case 'j':
            options.jobs = (unsigned)parse_number(argv[0], optarg, 1, 1024);
            break;
        case 'n':
            options.seeds = parse_number(argv[0], optarg, 1, UINT32_MAX);
            break;
        case 's':
            options.first_seed = parse_number(argv[0], optarg, 0, UINT64_MAX / 2);
            break;
        case 't':
            options.time_limit = (unsigned)parse_number(argv[0], optarg, 0, 86400);
            break;
        default:
            usage(argv[0]);
        }
    }
    if (argc - optind > 1) {
        usage(argv[0]);
    }
    select_tests(&selection, optind < argc ? argv[optind] : "");
    if (list) {
        for (size_t i = 0; i < selection.count; i++) {
            printf("%s\n", selection.names[i]);
        }
        return 0;
    }
    if (verbose) {
        return print_events(&selection, &options);
    }
    runner_run(selection.tests, selection.count, &options, report, &selection);
    printf("%zu tests with %llu seeds from %llu, %zu failed\n", selection.count,
           (unsigned long long)options.seeds, (unsigned long long)options.first_seed,
           selection.failed);
    return selection.failed != 0 || selection.count == 0;
}
