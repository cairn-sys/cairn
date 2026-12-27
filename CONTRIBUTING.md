# Contributing

Open an issue before a larger change, so that nobody works for nothing.

- `make check` must pass, and so must `make check SANITIZE=address,undefined`.
- A bug fix comes with a test that fails without it. A test names the situation it needs, and fails if no run reaches it.
- One change per commit, and every commit builds.
- Code follows `.clang-format`. Exported names start with `cairn_`.

A failing seed is a good bug report: send the command that the test printed, the compiler and the commit.

Contributions are licensed under the Apache License 2.0, like the rest of the project.
