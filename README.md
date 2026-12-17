# Copperline

Copperline is a proposed Python-free KiCad engine for AI agents. **This branch contains feasibility prototypes, not the production CLI or MCP server.** The first product phase targets editable schematics. PCB design follows in Phase 2.

## Run the local checks

The tested Windows setup used Git Bash, CMake 3.22 or later, Ninja, GCC, the libjq development files and Bun 1.4.5. The KiCad trials require KiCad 10.0.8 with its CLI, symbols and footprints. A running editor is not required.

From the repository root:

```sh
cmake -S prototype -B prototype/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc
cmake --build prototype/build
ctest --test-dir prototype/build --no-tests=error --output-on-failure
bun --no-install prototype/kicad.mjs
```

The five CTest checks do not run the real KiCad integration trial. With the [prototype dependencies](prototype/package.json) installed, run the trusted three-sheet fixture separately:

```sh
bun --no-install prototype/dual-trial.mjs --probe
```

The probe writes a fresh directory under the build directory. It never converts a user project. A successful probe does not qualify a new release. See the [prototype guide](prototype/README.md) for the expected output and limits.

## Verification profiles

Copperline selects `github-hosted` in [the root configuration](.c-cpp.json). To run the normal build and tests in a fresh directory, build the bundled checker once and rebuild after updates:

```sh
cmake -S .agents/skills/c-cpp-project/tools -B prototype/build/checker -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build prototype/build/checker
prototype/build/checker/c-cpp local --project .
```

Use the repository root, **not** `--project prototype`: the checker reads settings only from the selected directory. The functional run does not replace the separate KiCad trial or visual inspection. `GITHUB-HOSTED SKIPPED` means no remote result was checked. An explicit `verify` still requests the full suite.

Before merge, require **Copperline required checks** from [the workflow](.github/workflows/verify.yml) on the reviewed revision and an independent engineering review. See [what the prototype checks cover](docs/architecture.md#verification-on-github-hosted-runners). The workflow does not configure GitHub branch rules.

## Implement the Phase 1 spec

In a trusted Pi session at the repository root, run `/reload` after installing the project files.
Use `/implement-spec #1` for the [Phase 1 graph](https://github.com/Gopalzz-work/copperline/issues/1), or `/implement-spec #2` for one ticket.
The [project workflow](.agents/skills/copperline-spec/SKILL.md) requires the installed Matt Pocock `implement-spec` skill and Pi subagents.
It selects a fresh implementer and a separate read-only reviewer. Use an approved integration base with these files committed.
Do not use the experimental branch as the production baseline.

## Project references

- [Design documents](docs/README.md) and [glossary](GLOSSARY.md)
- [Overview layout](prototype/OVERVIEW.md) and [component placement](prototype/COMPONENTS.md)
- [Phase 1 on GitHub](https://github.com/Gopalzz-work/copperline/issues/1) and [session handoff](docs/HANDOFF.md)
- [Changelog](CHANGELOG.md) and [license](LICENSE)
