# Release notes for Copperline 1.0.0

Copperline 1.0.0 is a command line program for KiCad 10 schematics. This page tells a user what it does, what it does not do, how to install it and what its limits are. The [changelog](../CHANGELOG.md) has each change. These notes do not say that the version is published: see [the release review](release-review.md).

## What the program does

| Task | Command | Details |
| --- | --- | --- |
| Read a project, a part or a net | `inspect`, `lookup` | [Inspection](inspect-cli.md), [lookups](native-previews.md) |
| Check requirements, parts and saved stock data | `check requirements`, `check part`, `check stock` | [Requirements](requirements.md), [parts](part-evidence.md), [stock](stock-check.md) |
| Check a reviewed reference circuit | `check reference` | [Reference circuits](reference-circuits.md) |
| Write an editable KiCad project from a circuit and part records | `generate schematic` | [Schematic generation](schematic-generation.md) |
| Give a sheet a new layout | `relayout` | [Layout change](relayout-cli.md) |
| Preview a change, apply it, and undo it | `eval`, `tx` | [Edits](edits.md), [transactions](transactions.md) |
| Compare what KiCad reads with a reviewed expectation | `check schematic` | [Schematic check](schematic-check.md) |
| Move a project to a newer KiCad 10 | `check upgrade`, `upgrade` | [Upgrade](upgrade.md) |
| Calculate supplies, signal levels, losses and faults | `check rails`, `check stress` | [Rails](rail-check.md), [stress](stress-check.md) |
| Simulate a circuit or a system | `simulate circuit`, `simulate variation`, `simulate system` | [ngspice](circuit-simulation.md), [variation](variation-study.md), [OpenModelica](system-simulation.md) |
| Calculate net classes, widths and clearances for a later board | `check constraints`, `generate constraints` | [PCB constraints](pcb-constraints.md) |
| Make review drawings and lists | `generate review`, `generate bom` | [Review drawings](review-drawings.md), [lists](package.md#parts-list-and-test-points) |
| Record the decision of a person with a signature | `review` | [Review](review.md) |
| Copy one revision with its evidence, and examine the copy | `generate handoff`, `check handoff` | [Package](package.md) |
| Let an AI agent use the read-only operations | `mcp` | [MCP server](mcp-server.md) |

[The example panel](../fixtures/panel/README.md) uses most of these commands, from a brief to a package. All its companies, parts and values are synthetic.

## What the program does not do

- It makes no board. Placement, routing and fabrication files are the subject of [Phase 2](specs/2026-12-22-phase-2-pcb.md).
- It does not prove that a circuit works. A pass of the [schematic check](schematic-check.md) or of a [simulation](system-simulation.md#what-a-pass-does-not-prove) does not replace a measurement or the approval of a person.
- It does not approve a design. Only the [signature of a person](review.md#authority) does that, and no MCP tool can add a decision.
- A [package](package.md) gives no permission to make a board, to order parts or to start production.
- It does not look up stock online. [Live lookup](stock-check.md#live-lookup) is off.
- It has no certificate for functional safety, and [the manual C11 review](manual-review-c11.md) claims none.

## Systems

| System | What was tested | Source |
| --- | --- | --- |
| Ubuntu 24.04, x86-64 | The complete tests with KiCad 10.0.9, ngspice 42 and [OpenModelica](system-simulation.md#openmodelica). An upgrade from KiCad 10.0.8. Builds with GCC and Clang. | [Hosted checks](../.github/workflows/verify.yml), [package tests](release-review.md#what-the-tests-show-before-the-review) |
| Windows, x86-64 (hosted Windows Server 2025) | Build with MSVC, and the tests with a replacement for `kicad-cli`, ngspice and OpenModelica | [Script](../.github/checks/msvc-engine.ps1) |
| macOS 15 | Build with Apple Clang, and the same tests with the replacements | [Script](../.github/checks/engine-matrix.sh) |

So no automatic test runs this program with the real KiCad on Windows or macOS. The supported KiCad builds are [10.0.9 and 10.0.8](../profiles/kicad-10-builds.json).

## Install

You need KiCad 10.0.9 with its symbol and footprint libraries. The simulations also need [ngspice](circuit-simulation.md) or [OpenModelica](system-simulation.md#openmodelica).

**Build it from the source.** You need CMake 3.22 or later, Ninja and a C11 compiler.

```sh
cmake -S . -B build/engine -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build/engine
cmake --install build/engine --prefix install
install/bin/copperline --version
```

The last command writes `copperline 1.0.0`.

**On Windows,** you can also use `copperline.exe` from [the hosted checks](../.github/checks/msvc-engine.ps1). It contains the C runtime, so it needs no other installation. The file `copperline.exe.sha256` has its hash. Compare the two values:

```powershell
(Get-FileHash copperline.exe -Algorithm SHA256).Hash.ToLower()
Get-Content copperline.exe.sha256
```

Copperline finds an installed KiCad itself. If it finds more than one, it can stop with `ambiguous_toolchain`. Then set `KICAD_CLI` to the `kicad-cli` of the KiCad 10.0.9 or 10.0.8 that you use: see [the settings](inspect-cli.md#trusted-machine-settings).

## Before you use files of version 0.1.0

- Generate each [expectation](schematic-check.md#expectation) that has a finding again. **Compare the old and the new file before you accept the new one.** An expectation from a project repeats each error of that project.
- Write each package again. `check handoff` gives [`other_version`](package.md#examine-a-package) for a package of another version.
- A [replay](variation-study.md#replay) of a variation study of another version stops. Run the study again.

## Known limits

**Findings of KiCad**

- KiCad [does not report some faults](schematic-check.md#faults-that-kicad-does-not-report), for example in some uses of a sheet file that a project uses two or more times. Copperline then says nothing about them. Examine a new bus, a new no-connect mark and a new use of a sheet in KiCad.
- A finding can need a review after a harmless change, because Copperline compares [all inputs of its rule](schematic-check.md#the-inputs-of-a-rule).
- The state and the digest can change between two runs with the same files in two cases. KiCad can examine [only one object of a net at random](schematic-check.md#faults-that-kicad-does-not-report) for `net_not_bus_member`, `bus_to_bus_conflict` and `no_connect_connected`. Or [labels without a UUID](schematic-check.md#labels-without-a-uuid) have the same name as a power symbol. For the second case, save the project with KiCad one time.
- Copperline sees changes of an [installed library](schematic-check.md#rules-with-an-installed-library) only in part. An old finding of `lib_symbol_issues`, `lib_symbol_mismatch` or `footprint_link_issues` can stay `unchanged` after such a change. Examine these findings in KiCad.

**Projects**

- Only the KiCad 10 schematic format is supported. An older project needs a [conversion in a copy](roundtrip-cli.md#current-limits).
- A generated schematic has at most [512 components, 2,048 pins and 512 nets](schematic-generation.md#limits). Nobody reviewed the readability of its placement.
- In [a test with a reader](tracing-exercise.md), one of three answers from the drawings had a wrong pin.
- The content of a board in a project is [not compared](upgrade.md#limits).

**Systems**

- On Windows, paths and the command line can have [ASCII characters only](inspect-cli.md#texts).
- On Windows, a file that another program keeps open can [stop a change or a cleanup](transactions.md#limits). The error says so.
- On a FAT drive, a new file can have the [identity of an old one](roundtrip-cli.md#budgets). So the protection against a file that another program replaces is weaker there. Use an NTFS drive on Windows.
- `roundtrip`, `generate schematic`, `eval` and `upgrade` do not write into the libraries of an installed KiCad that they find. But other commands with `--output` do not check this, for example `generate review`, `relayout` and `generate handoff`. The last two write a copy of the project. These commands can make a new file or directory there, and an existing one stays as it is. Give `--output` a place outside of KiCad. See [the commands and the other limits](inspect-cli.md#commands-that-need-the-complete-search).
- Each other KiCad version is refused, also 10.0.10 and 11. The [profile data](../profiles/kicad-10-builds.json) has only 10.0.9 and 10.0.8. See [the selection rules](inspect-cli.md#selection-rules).
- On macOS, the memory of KiCad and of a simulator has [no limit](schematic-check.md#failures-of-a-tool).
- OpenModelica was tested on Linux x86-64, Ubuntu 24.04, with `v1.28.0-dev.beta.2+cmake`, package `1.28.0~dev.beta.2-1`. It was not tested on Windows and macOS. Another version is not refused, but its messages can be different, and then a run has no result. See [OpenModelica](system-simulation.md#openmodelica).

**Simulation models**

- **Copperline does not isolate ngspice or OpenModelica. Use only models that you trust.** They run as your user and can read what you can read. The limits for time, memory and size are [not a sandbox](system-simulation.md#isolation).

**Data and reviews**

- No engineer has reviewed [the shipped LM317 circuit](../reference-circuits/adjustable-linear-regulator/README.md). `check reference` says so.
- Nobody did the [live check with datasheets.md](datasheets-md.md#live-check-with-an-account).
- The [optional tscircuit adapter](tscircuit-adapter.md) builds a design on Linux only.
- The maintainer accepted the [exceptions from the coding rules](release-exceptions-1.0.0.md) on 30 December 2026. This is not a review of the code. No person with knowledge of C has reviewed the code.
