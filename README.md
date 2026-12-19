# Copperline

Copperline is a Python-free KiCad engine for AI agents. Phase 1 targets editable schematics. Phase 2 adds board design. **This slice contains the read-only production inspection CLI for KiCad 10 and offline prebuilt Circuit JSON, redistributable fixtures, specifications and verification tools.**

## Build and inspect locally

Use CMake 3.22 or later, Ninja, a C11 compiler and the supported KiCad 10.0.8 installation. From the repository root:

```sh
cmake -S . -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/engine
ctest --test-dir build/engine --no-tests=error --output-on-failure
cmake --install build/engine --prefix install
install/bin/copperline inspect fixtures/inspect-mini --part R1
install/bin/copperline inspect --circuit-json fixtures/circuit-json/dual-follower.json
```

The command reports project inventory, a selected part or net, and the resolved KiCad toolchain. The `--circuit-json <file>` form imports one prebuilt offline Circuit JSON file and reports its normalized physical pin graph without KiCad, subprocesses, network access or project writes. See the [inspection CLI reference](docs/inspect-cli.md) and [Circuit JSON reference](docs/circuit-json.md) for the machine-readable results, budgets, trusted settings and recorded toolchain profile. Synthetic-only development builds can pass `-DCOPPERLINE_REAL_KICAD_TESTS=OFF`.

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

The [workflow](.github/workflows/verify.yml) runs the production verification target on GitHub-hosted `ubuntu-24.04` with exact KiCad 10.0.8. It builds and installs the CLI outside the source and build trees, runs the named mandatory CTest cases including the scanner, Circuit JSON core, inspection report and installed `--circuit-json` cases, requires the production evidence gate, retains failure proofs and uploads the evidence artifact. `Copperline required checks` depends on that production job. The existing pinned [prototype fixture](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md) jobs remain additional regression checks; neither the prototype nor verifier self-tests substitute for production evidence. Keep the prototype branch separate.

Require **Copperline required checks** and independent human review on the exact revision before merge. The [production contract](docs/architecture.md#verification-on-github-hosted-runners) requires tests for the actual engine as it is implemented. The workflow does not configure GitHub branch rules.

## Implement the Phase 1 spec

In a trusted Pi session at the repository root, run `/reload` after installing the project files.
Use `/implement-spec #1` for the [Phase 1 graph](https://github.com/Gopalzz-work/copperline/issues/1), or `/implement-spec #2` for one ticket.
The [project workflow](.agents/skills/copperline-spec/SKILL.md) requires the installed Matt Pocock `implement-spec` skill and Pi subagents.
It selects a fresh implementer and a separate read-only reviewer. Use an approved integration base with these files committed.
Do not use the experimental branch as the production baseline.

## Project references

- [Design documents](docs/README.md) and [glossary](GLOSSARY.md)
- [Prototype overview layout](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/OVERVIEW.md) and [component placement](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/COMPONENTS.md)
- [Phase 1 on GitHub](https://github.com/Gopalzz-work/copperline/issues/1) and [session handoff](docs/HANDOFF.md)
- [Changelog](CHANGELOG.md) and [license](LICENSE)
