# Cairn

A replicated log in C. Three or more servers keep the same list of commands and go on when some of them crash, lose messages, or read back a damaged disk.

**Status: 0.1, not for production.** It has only run in the simulator and in benchmarks on one machine. There is no ready-made program for a real network and disk yet, and the interface may still change.

## What it does

- Orders commands from many clients and applies each one once, on every server in the same order.
- Repairs entries and snapshots that a disk returns damaged, and brings back a server whose disk was replaced. No operator is needed.
- Compares the state of the servers before it cuts the log, and stops one that went wrong.
- Changes the members, and upgrades from one version to the next, while it runs.

It stays correct as long as fewer than half of the disks fail for the same entry. The comment at the top of [`replica.h`](include/cairn/replica.h) says exactly what is promised, and what is not.

Wrong clocks and lost messages can make it wait, but not answer wrongly. It does not protect against servers that lie on purpose.

## How it is used

The library has no thread, socket, file or clock of its own. A program passes in what happened and carries out what the library asks for, so the same input always gives the same output.

```c
struct cairn_replica *replica = cairn_open(&config, &host);

cairn_tick(replica, now);
cairn_receive(replica, from, message, size);
cairn_synced(replica, ticket, succeeded);
cairn_append(replica, client, request, first_open, command, size);
```

[`examples/counter.c`](examples/counter.c) is a complete program with three servers, one of which gets damaged and repaired. The [documentation](https://cairn-sys.github.io/cairn/) explains how to write your own.

`host` holds the functions that send, write, sync and apply. All memory is allocated in `cairn_open`, and storage never grows beyond the size it is given.

## Building

It needs a C11 compiler, GNU Make and a little-endian machine. There are no dependencies.

```sh
make
make check
make install PREFIX=/usr/local
```

## Testing

The tests run a whole cluster on one thread, with a network and disks that fail on purpose. One number, the seed, decides everything that is left to chance. So every failure can be repeated, and prints the command for it.

```sh
make check SEEDS=5000 FIRST_SEED=1000
make check SANITIZE=address,undefined
make check SANITIZE=memory CC=clang    # Linux
build/tests/run damage/                # one group
build/tests/run -v -n 1 -s 7 read/     # every event of one run
```

The simulator is a library too, `libcairnsim.a`, with its interface in [`sim.h`](include/cairn/sim.h).

## Source

| File | Content |
| --- | --- |
| `src/storage.c` | Two halves of storage, the journal, recovery |
| `src/log.c` | Entries, members, requests of clients |
| `src/election.c`, `leader.c`, `follower.c` | Terms and replication |
| `src/repair.c` | Unreadable entries: ask, repair, drop |
| `src/snapshot.c` | Snapshots, and comparing them |
| `sim/` | The simulated network, disks and clients |
| `examples/`, `docs/` | A first program, and the documentation (`make docs`) |
| `CairnProblem/` | Checked statements of the decisions in the C sources |

## License

Copyright 2026 Raja Babu. Licensed under the [Apache License 2.0](LICENSE).
