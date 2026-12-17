# Copperline

Copperline is a proposed Python-free KiCad engine for AI agents. Phase 1 targets editable schematics. Phase 2 adds board design. **This branch contains the specification, agents and verification tools, not the production engine.**

## Run the local checks

Use CMake 3.22 or later, Ninja and a C11 compiler. From the repository root:

```sh
cmake -S .agents/skills/c-cpp-project/tools -B build/checker -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/checker
ctest --test-dir build/checker --no-tests=error --output-on-failure
build/checker/c-cpp local --project .
```

The [root configuration](.c-cpp.json) selects the bundled verifier's own functional tests until [issue #2](https://github.com/Gopalzz-work/copperline/issues/2) introduces a production target. The verifier reports zero project-owned sources because it excludes bundled tools from engine analysis. A local pass does not check GitHub or establish engine readiness.

## Hosted verification

The [workflow](.github/workflows/verify.yml) tests the verification tools from this revision. It checks out the [experimental fixture](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md) separately at `37a5dfb`. The fixture tests exercise the harness, not a production CLI. Keep the prototype branch separate. Run the [KiCad trial](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md#real-tsx-repeated-sheets-and-a-dual-op-amp) in its own checkout.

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
