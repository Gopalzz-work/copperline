# Copperline

Copperline is a Python-free KiCad engine for AI agents. Phase 1 is the schematic program for KiCad 10, with version 1.0.0. Phase 2 adds board design: [the changes of each part](docs/changes/). [The release notes](docs/release-notes-1.0.0.md) say what version 1.0.0 does, what it does not do, how to install it and what its limits are.

## Build and inspect locally

Use CMake 3.22 or later, Ninja, a C11 compiler and the supported KiCad 10.0.9 installation. From the repository root:

```sh
cmake -S . -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/engine
ctest --test-dir build/engine -j 3 --no-tests=error --output-on-failure
cmake --install build/engine --prefix install
install/bin/copperline inspect fixtures/inspect-mini --part R1
install/bin/copperline inspect --circuit-json fixtures/circuit-json/dual-follower.json
install/bin/copperline check requirements fixtures/requirements/requirements-resolved.json --measure PWR-01 nominal 5 V --measure PWR-01 worst_case 5.4 V
install/bin/copperline check part fixtures/part-evidence/records/resistor.json
```

The command reports project inventory, a selected part or net, and the resolved KiCad toolchain. The `--circuit-json <file>` form imports one prebuilt offline Circuit JSON file and reports its normalized physical pin graph without KiCad, subprocesses, network access or project writes. The two checks return exit status 3 when a check failed or is not complete, as in the first example. See the [inspection CLI reference](docs/inspect-cli.md) and [Circuit JSON reference](docs/circuit-json.md) for the machine-readable results, budgets, trusted settings and recorded toolchain profile. The `copperline roundtrip <project> --copy <new-dir>` slice adds byte-preserving copies, one child `Value` edit, toolchain-only recording and explicit format-conversion copies on separate directories. See the [round-trip CLI reference](docs/roundtrip-cli.md) for modes, refusals, budgets and verification cases.

The requirements command reads structured requirements, reports questions by requirement ID, accepts a load-mode resolution and evaluates evidence for named requirement IDs and operating points. See [requirements validation](docs/requirements.md) for the schema, CLI grammar, reports and budgets.

The `check part` command compares a reviewed part record with the installed official KiCad symbol and footprint libraries. It works offline and changes no file. It checks pin numbers, functions, electrical types, units, footprint pads, pitch, body and polarity. It reports a verified match, a confirmed miss, unresolved evidence or an unavailable installation. With `--reviewed <binding.json>` it compares an earlier review with the installed libraries. With `--open-symbols` it lists each stock symbol that no proof rules out. See [part evidence](docs/part-evidence.md) for the record, the report and the limits.

The `check stock` command compares the quantities for a build with the stock in one saved provider response. It works offline and changes no file. Old, missing or ambiguous data gives `unknown`, never a pass. Live lookup is off and not verified. See [stock check](docs/stock-check.md).

The `check reference` command checks the instances of a reviewed reference circuit: operating conditions, exact pins, calculated values and limits. After a change it names each item that needs a new review. See [reference circuits](docs/reference-circuits.md) for the files, the report and the limits.

The `check rails` command examines the current budgets, supply ranges, logic levels, back-power paths, connector roles and power sequences of a circuit: `copperline check rails <model.json>`. A reviewed rail model states the numbers that the circuit, the requirements and the part records cannot give. A missing, unreviewed or changed number does not pass, and an absolute maximum never replaces an operating limit. A pass is not a verified design. See [rail check](docs/rail-check.md) for the model, the report and the limits.

The `check stress` command compares each part with its derated limits and follows faults to all loads that they reach: `copperline check stress <model.json>`. A reviewed stress model adds the ambient temperature, the derating policy, the manufacturer curves, the protection parts and the faults to the rail model. A pass is a calculation. It is not a test, and it shows no EMC or safety compliance. See [stress check](docs/stress-check.md).

The `generate schematic` command writes a draft KiCad 10 project from a Circuit JSON file and part records: `copperline generate schematic <plan.json> --output <new-directory>`. It uses the official symbols first and generates a symbol in the project library only for a confirmed miss. It reads the files again and compares each part, pin and net with the input before it publishes them. It never changes an earlier revision or an installed library. See [schematic generation](docs/schematic-generation.md) for the plan, the output, the refusals and the limits, and [schematic overview](docs/schematic-overview.md) for functional blocks with traceable paths.

The `relayout` command gives one existing sheet a new layout in a copy of the project: `copperline relayout <project> --sheet <file> --output <new-directory>`. It moves connected blocks and compares all connections, symbols and texts with the source before it publishes the copy. See [the layout change](docs/relayout-cli.md).

The `check schematic` and `check upgrade` commands run KiCad on private copies: `copperline check schematic <project> --expect <expectation.json>` compares the parts, the connected pins and the findings of KiCad with a reviewed file from `copperline generate expectation`, and `copperline check upgrade <project>` compares a project with its upgrade and gives one verdict. They do not change the project. See [schematic check](docs/schematic-check.md).

The `generate review` command makes a package for a person who reviews a schematic: `copperline generate review <project> --output <new-directory>`. It has the drawings of KiCad in black on white, a pin index, connector tables with each unknown fact, and separate lists of electrical findings and drawing findings. It has no score. See [review drawings](docs/review-drawings.md).

The `check constraints` command calculates the net classes, track widths, clearances and creepage distances: `copperline check constraints <model.json>`. A reviewed constraint model and a reviewed process profile state the budgets, the methods and the limits of the manufacturer. The `generate constraints` command also writes them as KiCad 10 net classes and custom rules for a generated project: `copperline generate constraints <model.json> --project <schematic directory> --output <new-directory>`. It writes nothing for a conflict or a missing input. See [PCB constraints](docs/pcb-constraints.md) for the models, the calculation, the rules and the limits.

The `simulate system` command compares a reviewed Modelica model with the requirements in the installed OpenModelica: `copperline simulate system <scenario.json> --output <new-directory>`. It runs each corner of each operating point and writes the report and the values to a new directory. A pass is evidence for the model, and not for the circuit on the board. See [system simulation](docs/system-simulation.md).

The `simulate circuit` command runs a reviewed test bench with ngspice: `copperline simulate circuit <project> --bench <bench.json> --requirements <requirements.json> --output <new-directory>`. It uses the netlist of KiCad, compares each measured value with a requirement, and keeps the input and the result of each run. A pass is evidence for the models and not an approval. See [circuit simulation](docs/circuit-simulation.md).

The `simulate variation` command shows how the reviewed variation of components changes one measurement: `copperline simulate variation <project> --study <study.json> --bench <bench.json> --requirements <requirements.json> --output <new-directory>`. It runs the corners, a sensitivity study and random samples with a seed, and it can compare them with an earlier study. The samples never replace a limit or a test of real hardware. See [variation study](docs/variation-study.md).
To move a project to a newer installed KiCad, run `copperline upgrade <project>`, and then the command that its report gives. The original project does not change. See [upgrade a project](docs/upgrade.md).

To see which requirements are proved and what a person must still decide, run `copperline review <name>.review.json`. A person approves an exact revision with a signing key that has a password, so an agent cannot approve its own work. See [review a design](docs/review.md).

The `generate handoff` command copies one exact revision with all its evidence to a package: `copperline generate handoff <name>.review.json --output <new-directory>`. `copperline check handoff <directory>` examines the package later. A package is a draft until a person signs it. `generate bom` writes the parts list and the test points. [The example panel](fixtures/panel/README.md) shows the complete workflow with one command. See [package a design](docs/package.md).

The `lookup` and `preview` commands answer from the project files: the pins of a net, or the result of a new value or a new place before the edit. In the MCP server, a repeated request starts no KiCad process if the session can keep the installation. A preview writes no file and is not a verification. See [fast lookups and previews](docs/native-previews.md) and the [benchmark](docs/benchmark.md).

The `mcp` command gives inspections, checks, lookups and previews to an AI agent through the Model Context Protocol on standard input and output: `copperline mcp --root <directory>`. It reads only below the root and cannot approve a design. It changes no file of a design. Two tools write new files: `request_decision` adds a request to the engineer, and `edit_board` writes a new directory with the changed project, as a preview. See [MCP server](docs/mcp-server.md) for the tools, the result and the limits.

The `import part` command converts a saved response of the optional service datasheets.md to a draft part record. It works offline and needs no credential. A person must compare the draft with the manufacturer document and complete it. See [part evidence from datasheets.md](docs/datasheets-md.md).

A configure step without `CMAKE_BUILD_TYPE` gives a `Release` build. Synthetic-only development builds can pass `-DCOPPERLINE_REAL_KICAD_TESTS=OFF`.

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
CTEST_PARALLEL_LEVEL=4 build/checker/c-cpp local --project .
```

The [root configuration](.c-cpp.json) selects the production CMake project with `.` as its host and keeps `verification: github-hosted`. The local verifier builds the owned engine sources and runs the production functional tests, including the requirements unit tests, fixture oracles and installed CLI cases, then reports that hosted evidence is outstanding. It leaves out the [board parts](docs/agents/board-parts.md) of Phase 2, and its build log says `NOT BUILT and NOT TESTED`. `verify.sh production` builds and tests them. The local verifier stops the complete CTest command after 300 seconds. `CTEST_PARALLEL_LEVEL=4` runs four tests at the same time and keeps the run below that limit. On a slow computer, run the command three times, with `COPPERLINE_TEST_PART` set to `other`, `real-kicad` and `real-schematic`, as `verify.sh` does. Each run then has the full 300 seconds for its part of the tests. Without the real KiCad, only `other` has tests. Remove the variable after that. Without it, all tests run. Each test has its own work directory, and the tests can run at the same time and in any order. In PowerShell, set `$env:CTEST_PARALLEL_LEVEL = 4` first. On Linux, the synthetic cases do not see an installed KiCad, so they do not start it in each command. They see it in sanitizer and coverage builds, and if the path of the build directory contains a space or a colon. A new case that `copperline_add_installed_case` registers gets this default from [test_helpers.cmake](engine/tests/test_helpers.cmake). A case that tests discovery calls `cp_show_host_kicad()`, and a case that needs the real KiCad uses `add_test`. A local pass does not check GitHub or establish merge readiness.

## Hosted verification

The [workflow](.github/workflows/verify.yml) runs only on GitHub-hosted runners with read-only `contents: read` permissions and commit-SHA pinned actions. The four `acceptance` jobs and the `production` job check the exact candidate revision on `ubuntu-24.04`. Each `acceptance` job installs pinned KiCad 10.0.9 and runs `verify.sh production-part`, which builds the same program and runs [one part of the tests](.github/checks/test-parts.cmake). The `production` job runs `verify.sh production-join`, which [requires each test one time](.github/checks/production-parts.sh) from all parts. `verify.sh production` does the same work on one computer: it builds and installs the production CLI outside the source and build trees, runs the named mandatory CTest cases including the scanner, Circuit JSON core, inspection report and installed `--circuit-json` cases, requires the revision-bound [production evidence gate](.github/checks/production-evidence.cmake), retains failure proofs and diagnostic artifacts. `Copperline required checks` depends on `portable`, `engine`, `macos`, `msvc`, `windows`, `engineering`, `measurement`, `coverage`, `acceptance`, `production` and `authoring`. If each input is equal to the inputs of an earlier complete run, the jobs [use its result](docs/agents/result-reuse.md). The `authoring` job tests the [optional tscircuit adapter](docs/tscircuit-adapter.md), which the engine does not need.

The `engine` job builds and tests the owned engine for Linux GCC and Clang in Debug and Release with warnings as errors. The `macos` job does this with Apple Clang, and the `msvc` job with MSVC. The Debug tests of `engine`, and the tests of the two other jobs, run in parts on different computers, [each test in one part](.github/checks/test-parts.cmake). The `windows` job runs the prototype contracts with MSVC in Debug, Release and ASan, the KiCad trials and the proofs of the Windows scripts. The `engineering` matrix runs the local verifier with the real KiCad (`verify`, `verify-real-kicad` and `verify-real-schematic`, which each run one of the three parts of `verify.sh local`) and owned-engine `engine-static-*` (Safety-critical clang-tidy and Cppcheck, each source in one part), `engine-sanitize-*` (ASan plus UBSan, each test in one part), `engine-tsan-*` (explicit not-applicable or TSan evidence, each test in one part), `engine-fuzz-*` (bounded AFL++ parser fuzzing, each mode in one part) and `engine-qualify-and-coverage` (redistributable-fixture qualification comparison and K2 data-only profile evidence, then the coverage of the prototype). Two short checks share a job where this makes the workflow no slower: at most 51 jobs start together. The existing pinned [prototype fixture](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md) jobs remain additional regression checks; neither the prototype nor verifier self-tests substitute for production evidence. Keep the prototype branch separate.

The two `measurement` jobs run the tests of the engine with coverage, each with one of the same two parts. The `coverage` job requires both parts of the same revision, merges their profiles and applies the reviewed [coverage baseline](engine/coverage-baseline.json) and the thresholds of `engine/coverage`. `bash .github/checks/engine-coverage.sh` does the complete run on one computer.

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
