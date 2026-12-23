# Cairn

A message transport and replicated state machine for Linux, designed for predictable tail latency.

A cairn is a stack of stones that marks a path. Each entry in the log is one stone: once placed, it does not move, and every replica follows the same trail after a crash or a network split.

## Status

Design stage. There is no code yet, and nothing here has been measured.

## Goals

- Messages are the unit of delivery, so one lost message does not hold up the others.
- Processes on one host share memory instead of copying.
- Encryption follows message boundaries, not a byte stream.
- A replicated log keeps a safe slow path under a one-round-trip fast path.
- Every input is logged, so any run can be replayed exactly.

## Not goals

- A SQL or analytics database.
- A general message broker.
- Peak average throughput at the cost of p99.9 and p99.99 latency.
