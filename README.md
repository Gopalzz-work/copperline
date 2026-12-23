# Copperline

Copperline is a Python-free KiCad engine for AI agents. Phase 1 targets editable schematics. Phase 2 adds board design. **This slice contains the read-only production inspection CLI for KiCad 10, redistributable fixtures, specifications and verification tools.**

## Build and inspect locally

Use CMake 3.22 or later, Ninja, a C11 compiler and the supported KiCad 10.0.8 installation. From the repository root:

```sh
cmake -S . -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/engine
ctest --test-dir build/engine --no-tests=error --output-on-failure
cmake --install build/engine --prefix install
install/bin/copperline inspect fixtures/inspect-mini --part R1
```

The command reports project inventory, a selected part or net, and the resolved KiCad toolchain. See the [inspection CLI reference](docs/inspect-cli.md) for the machine-readable result, budgets, trusted settings and the recorded toolchain profile. The `copperline roundtrip <project> --copy <new-dir>` slice adds byte-preserving copies, one child `Value` edit, toolchain-only recording and explicit format-conversion copies on separate directories. See the [round-trip CLI reference](docs/roundtrip-cli.md) for modes, refusals, budgets and verification cases. Synthetic-only development builds can pass `-DCOPPERLINE_REAL_KICAD_TESTS=OFF`.

Both commands also accept a KiCad board file. They read the complete board without a loss, copy it, and can change the width of one track:

```sh
install/bin/copperline inspect board.kicad_pcb
install/bin/copperline roundtrip board.kicad_pcb --copy new.kicad_pcb
```

The [board format reference](docs/kicad-board-format.md) gives the options, limits and the steps to add a KiCad version. A new board format needs a data file and test boards. It needs no C change, unless KiCad changes one of the [few names and rules in C](docs/kicad-board-format.md#names-and-rules-in-c).

## Run the local checks

From the repository root:

```sh
cmake -S .agents/skills/c-cpp-project/tools -B build/checker -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/checker
ctest --test-dir build/checker --no-tests=error --output-on-failure
build/checker/c-cpp local --project .
```

The [root configuration](.c-cpp.json) selects the production CMake project with `.` as its host and keeps `verification: github-hosted`. The local verifier builds the owned engine sources and runs the production functional tests, then reports that hosted evidence is outstanding. A local pass does not check GitHub or establish merge readiness.

## Hosted verification

The [workflow](.github/workflows/verify.yml) runs only on GitHub-hosted runners with read-only `contents: read` permissions and commit-SHA pinned actions. The `production` job checks the exact candidate revision on `ubuntu-24.04`: it installs pinned KiCad 10.0.8, builds and installs the production CLI outside the source and build trees, runs the named mandatory CTest cases, requires the revision-bound [production evidence gate](.github/checks/production-evidence.cmake), and retains diagnostic artifacts. `Copperline required checks` depends on `portable`, `engine`, `windows`, `engineering` and `production`.

The `engine` job builds and tests the owned engine for Linux GCC and Clang and macOS Apple Clang in Debug and Release with warnings as errors. The `windows` job builds and tests the owned engine with MSVC in Debug and Release. The `engineering` matrix also runs owned-engine `engine-static` (Safety-critical clang-tidy and Cppcheck), `engine-sanitize` (ASan plus UBSan), `engine-tsan` (explicit not-applicable or TSan evidence), `engine-coverage` (reviewed [coverage baseline](engine/coverage-baseline.json) and line/branch thresholds), `engine-fuzz` (bounded AFL++ parser fuzzing) and `engine-qualify` (redistributable-fixture qualification comparison and K2 data-only profile evidence). The existing pinned [prototype fixture](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md) jobs remain additional regression checks; neither the prototype nor verifier self-tests substitute for production evidence. Keep the prototype branch separate.

The tested KiCad build list lives in [profiles/kicad-10-builds.json](profiles/kicad-10-builds.json). Qualification fixtures are pinned by content hash in [fixtures/qualification.json](fixtures/qualification.json). The [manual Power of Ten, CERT C and MISRA-informed review](docs/manual-review-c11.md) records reviewed rules, analyzer exceptions and the pending human review; it claims no certification. Require **Copperline required checks** and independent human review on the exact revision before merge. The [production contract](docs/architecture.md#verification-on-github-hosted-runners) requires tests for the actual engine as it is implemented. The workflow does not configure GitHub branch rules.

## Implement the Phase 1 spec

In a trusted Pi session at the repository root, run `/reload` after installing the project files.
Use `/implement-spec #1` for the [Phase 1 graph](https://github.com/Gopalzz-work/copperline/issues/1), or `/implement-spec #2` for one ticket.
The [project workflow](.agents/skills/copperline-spec/SKILL.md) requires the installed Matt Pocock `implement-spec` skill and Pi subagents.
It selects a fresh implementer and a separate read-only reviewer. Use an approved integration base with these files committed.
Do not use the experimental branch as the production baseline.

## Project references

- [Design documents](docs/README.md) and [glossary](GLOSSARY.md)
- [Manual Power of Ten, CERT C and MISRA-informed review](docs/manual-review-c11.md)
- [Profiles](profiles/kicad-10-builds.json), [board format data](profiles/kicad-10-board.json), [qualification fixtures](fixtures/qualification.json) and [coverage baseline](engine/coverage-baseline.json)
- [Prototype overview layout](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/OVERVIEW.md) and [component placement](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/COMPONENTS.md)
- [Phase 1 on GitHub](https://github.com/Gopalzz-work/copperline/issues/1) and [session handoff](docs/HANDOFF.md)
- [Changelog](CHANGELOG.md) and [license](LICENSE)
