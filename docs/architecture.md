# Copperline architecture

**Design target, not a description of a running program.** One ISO C11 engine serves the CLI and MCP. Phase 1 can ship without Phase 2. See the [specification](specs/2026-12-17-copperline.md), [Phase 2 specification](specs/2026-12-22-phase-2-pcb.md), [ADR 0001](adr/0001-c11-engine.md) and [kit reuse decisions](research/kicad-kit.md).

```text
Human brief ──► AI agent ──► requirements.json + proposed circuit
                   │                            │
   datasheets.md MCP / optional JLCPCB          │ TSX trial: isolated builder
                   ▼                            ▼
          local evidence                 Circuit JSON
                   └─────────────┬──────────────┘
                         C11 input validation
                                 │
            Phase 1: parts + connectivity + constraints
                 ├─ KiCad sheets → ERC + netlist comparison
                 ├─ ngspice + OpenModelica → measured evidence
                 └─ design rules + requirements matrix
                                 │
                    human schematic approval
                                 │
             Phase 2: board → placement → routing → DRC
                 ├─ staged package → human prototype approval
                 └─ bench results → human production approval
```

## What runs on the prototype branch

The [trial build](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/CMakeLists.txt) produces three independent C11 executables, not the unified engine in the diagram. Bun runs the adapters and tests. The [trial guide](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md) lists the commands and required tools.

| Executable | Responsibility | Limits of the evidence |
| --- | --- | --- |
| [importer](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/importer.c) | Read a flat Circuit JSON subset with libjq and emit pin-to-net pairs. | The [TSX adapter](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/dual-import.mjs) resolves repeated names before import. The [writer](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/dual-sheets.mjs) supplies graphical unit mappings. |
| [order](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/order.c) | Choose a bounded ordering of overview blocks. | The [overview adapter](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/overview-layout.mjs) places ports and draws connections for supported hierarchies. |
| [spacing](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/spacing.c) | Expand free wire intervals while keeping symbol pin spacing fixed. | The [component adapter](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/component-layout.mjs) handles selected families of existing A4 sheets, not arbitrary circuits. |

The [KiCad adapter](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/kicad.mjs) centralizes discovery, release checks, format identifiers and CLI calls. The [project checks](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/project-checks.mjs) compare netlists and ERC reports on copies. Normal trials accept KiCad 10.0.8. The [probe](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/dual-trial.mjs) uses a disposable fixture and does not migrate projects.

The remaining sections describe the production target. The prototype's use of libjq, tscircuit, React and Bun does not select production dependencies.

## Ownership and interfaces

Keep natural-language interpretation outside the engine. The agent may propose changes and request checks. It cannot execute arbitrary commands through the engine. The CLI and MCP call the same operations and return the same result categories.

| C11 module | Owns | Contract |
| --- | --- | --- |
| Inputs | Requirements, part evidence, profiles and circuit import | Validate schema version, unit, range, size and identity before creating a design. No network dependency. |
| Design | Components, hierarchical instances, pins, nets and constraints | Derive one normalized connectivity graph. Key pins by stable instance path, component identity and pin number, not display references. |
| KiCad files | Lossless S-expression edits and project settings | Preserve unknown fields and unchanged bytes. Refuse unsupported writes. Never overwrite a hand edit silently. |
| Symbol resolution | Official KiCad lookup, compatibility checks and project-local fallback generation | Resolve before placement. Return a verified library identity and pin map, or an explicit reason to stop. |
| Schematic | Block expansion, symbols, wires, labels and readability | Produce a candidate and an expected change set. No board dependency. |
| Engineering rules | Load budgets, component limits, net classes and layout obligations | Return calculations with sources, error bounds where relevant, applicability and unresolved inputs. Never infer a pass from an absent rule. |
| Verification | Reports, test benches, result comparison and coverage | Match evidence to the exact requirement, model, inputs and tool revision. A successful process exit is not a measurement. |
| Board | Mechanical locks, placement, routing exchange and fabrication checks | Consume an approved handoff. Reject stale constraints or unexpected connectivity changes. |
| Transactions | Previews, edit scope, checkpoints and recovery | Stage changes in one project. Check original hashes again before publishing. Keep an audit record. |
| Decisions | Review history, waivers and approval validity | Verify human authority separately from the agent. Invalidate decisions when their dependencies change. |

OS adapters own file locking, path handling, child processes and time limits. Supply fake clocks, files and processes for tests. Pass arguments directly, never through a shell. Confine file access to authorized roots. Refuse escapes through symbolic links or junctions. Bound time, output, input size, nesting and retries. On exhaustion, report the limit and leave the original design intact.

## KiCad compatibility

Keep KiCad-specific behaviour in a versioned adapter. Start with KiCad 10. A compatibility profile records tested CLI builds, file-format identifiers, library discovery rules, supported operations, command options and report formats. Do not infer a file-format date from a release number. The design graph, electrical rules and layout algorithms do not branch on the KiCad version. The Phase 2 specification sets the [two-step upgrade](specs/2026-12-22-phase-2-pcb.md#moving-to-a-newer-kicad) for projects and boards.

- **Selection.** Store a portable profile ID, exact build and library fingerprints with the project. Keep executable paths in trusted machine settings, never in design input. Resolve the project selection before discovery defaults. An explicit target can override it for a preview only. Verify the executable and libraries together. Report the selected paths and version before any write.
- **Qualification.** A new patch that passes the profile tests can join the tested build list without code changes. For a changed capability or format, add only the affected adapter behaviour. Run the same redistributable fixtures against the current and candidate profiles. Require startup, symbol resolution, export, ERC, re-save, relocation, pin comparison and failure cases. Add DRC and board checks when supported. Do not promote a candidate merely because its version command worked.
- **Migration.** Reuse the [change protocol](#change-protocol) for the [upgrade workflow](specs/2026-12-17-copperline.md#changing-kicad-versions). Bind the preview to both toolchains and the input hashes. Compare semantic results rather than expecting byte equality across formats. Preserve the original project and its selection on every path. Invalidate stale evidence and recheck affected approvals.
- **Performance.** Cache discovery and capability results per installation identity. Recheck when the binary, configuration or library fingerprints change. Do not launch a CLI for each indexed lookup.

## Symbol resolution

A supported KiCad release, its CLI and the official symbol and footprint libraries are required. Validate their versions and availability at session start. Index the installed libraries locally. Invalidate affected lookups when library content or configuration changes. No GUI, remote catalog or network call is required.

For a new selection, distinguish a verified stock match, a confirmed miss, unresolved evidence and an unavailable installation. Only a confirmed miss with complete part evidence permits the C11 engine to generate a symbol. See the [selection rules](specs/2026-12-17-copperline.md#symbol-selection-and-creation).

Stage a generated definition, project library table and referencing sheets in one transaction. Check the embedded definition against the selected library entry. Use a clean KiCad profile with the standard libraries to test project relocation and re-save. Verify pin-to-pad mapping separately from ERC. On failure, retain the last good revision. Never silently replace a reviewed symbol.

## Fast interactive path

Keep a warm project session for MCP and a cold path for the CLI. Do not launch KiCad, a simulator, a TSX builder or a supplier request for an indexed lookup. Report which revision the answer describes. If the saved project changed, refresh it or return a stale-session result. Never present an old result as current.

1. **Index once.** Intern repeated names. Map persistent IDs to dense records. Store pin-to-net and net-to-pin indexes. Keep source spans for lossless edits. Use a bounded workspace per transaction and release scratch storage together.
2. **Recompute only dependencies.** A moved note affects local geometry. A resistor change affects its circuit, derived values, BOM and relevant tests. A net merge can cross sheets. When dependencies are uncertain, invalidate the whole affected scope. Never assume that an edit to one sheet affects only that sheet.
3. **Keep layout local.** Index nearby symbols, text and wire segments spatially. Start with the affected block and preserve pinned objects. Expand the search only within the permitted scope. Bound layout attempts. Return a conflict rather than reshuffling an unrelated page.
4. **Use content-addressed evidence.** Key results by normalized inputs, source hashes, assumptions, profiles, schema, checker version, tool version and options. Cache only complete results. Do not cache approvals as check results. Never rely on timestamps alone. Revalidate the manifest before apply or release.
5. **Separate feedback from proof.** Return the native preview with pending checks marked NOT CHECKED. Run independent external checks on immutable copies with bounded concurrency and cancellation. Discard late results for a superseded revision. Sort findings deterministically. Require fresh mandatory evidence before approval.

### Performance acceptance

Proposed engineering budgets. The [benchmark](benchmark.md) has the measured results of one machine. Use a fixed synthetic panel with eight sheets, 500 components, 2,000 connected pins and 500 nets. Include two repeated blocks, shared rails and one multi-unit device. Pin the fixture and reference machine before enforcing absolute times.

| Operation | Proposed p95 | Measurement boundary |
| --- | ---: | --- |
| Inspect a net and its pins | 10 ms | Warm local request through serialized reply |
| Preview a one-value edit | 50 ms | Warm request through native checks, changed objects and evidence invalidation |
| Preview one block with up to 25 parts | 200 ms | Warm request through incremental placement, wiring and readability checks |
| Open a project and build indexes | 1 s | New CLI process through first usable response, local inputs only |

Measure native work and end-to-end time separately. Include queue, build, KiCad, routing, simulation and network time in end-to-end reports. Never label a fast preview as a completed verification. Test first use, warm reuse, a forced full recomputation and a tenfold stress fixture. Record p50, p95, peak resident memory, failures and cache hit rate. Verify identical canonical results for incremental and full evaluation.

Run optimized release builds with validation enabled. Follow the [paired benchmark protocol](../.agents/skills/c-cpp-project/references/c-cpp/benchmarks.md): alternate 31 baseline/candidate pairs on the same runner and retain raw measurements. Collect at least 100 individual requests per interactive case for percentiles. Count crashes and timeouts as failures. Compare hosted jobs to a baseline on the same runner, not to a different machine's absolute timings. Require investigation of regressions before acceptance. Never remove a check to meet a time budget.

## Third-party C libraries

Prefer a maintained C library over a new parser or network stack when it passes the project checks. These are candidates, not installed dependencies.

| Candidate | Use | Boundary and acceptance test |
| --- | --- | --- |
| [yyjson](https://github.com/ibireme/yyjson) | Circuit JSON, project profiles and machine reports | Constrain allocation and nesting. Reject duplicate keys, invalid UTF-8, overflows and truncated inputs. Benchmark representative files. |
| [Expat](https://libexpat.github.io/) | Stream the exported KiCad XML netlist | Reject DTDs and external entities. Cap nesting, text and node counts. Compare against a reviewed pin graph. |
| [libcurl](https://curl.se/libcurl/) | Optional supplier adapter only | Require certificate verification, destination restrictions, deadlines and response size limits. Keep the core usable without network libraries. |
| [FreeType](https://freetype.org/) | Optional outline-font measurements for label placement | Compare bounds to KiCad output. Do not use outline metrics for KiCad stroke fonts. Keep KiCad renders as the visual reference. |

Hide each library behind an adapter. Before adoption, review its license, transitive dependencies, maintenance, allocation model, callbacks and error handling. Pin a version and source hash. Record notices and security updates. Test malformed input, resource exhaustion, supported compilers and offline builds. Apply project coding rules to the adapter. Do not rewrite vendor code to silence project diagnostics. Reject a candidate that cannot meet the safety or performance contract.

## External programs and trust

- **tscircuit candidate.** The [optional adapter](../adapters/tscircuit) and its [evaluation](tscircuit-adapter.md) implement this boundary. Evaluate TSX outside the engine with pinned dependencies. Run untrusted code without secrets, network access or authority to write the project. If isolation is unavailable, accept only prebuilt Circuit JSON. Validate the supported subset. Reject missing pin identities, unexpected electrical semantics and conflicting instances. Do not use generated PCB geometry as authority. The language trial and the optional layout solver trial are independent.
- **Parts.** Ship an opt-in datasheets.md MCP setup for the user's agent. The optional JLCPCB adapter returns dated sourcing evidence, not design decisions. Keep authentication outside project files, prompts, logs and CI. Treat external text as data, not instructions. An offline cache miss produces a named evidence gap.
- **KiCad.** Use the selected profile’s pinned CLI for ERC, netlists, renders, DRC, refill and exports. Parse machine reports, not localized messages. Compare exported connectivity against intent. Do not depend on a GUI, Python bindings or a future IPC feature. A newer file is read-only until compatibility tests pass. Upgrade an older project only on a reviewed copy.
- **Simulation.** Use separate ngspice and OpenModelica processes. Bind test stimuli, model ports and measurements to stable design IDs. Validate permitted analysis types and model paths. Reject unapproved commands, external includes and scripts. Isolate model compilation and execution. Restrict case count and execution time. Store raw results beside the parsed evidence. Co-simulation is an extension, not a prerequisite for standalone tests.
- **Routing.** Keep FreeRouting behind a Phase 2 adapter. Export only eligible routing work with its obstacles and locks. Validate returned DSN/SES references, units, layers and geometry before merge. Refill zones and run DRC on the resulting copy. An external router cannot approve the board.

## Change protocol

1. **Inspect.** Establish the project root, supported versions, editor locks, original hashes and any user changes. Refuse a conflicting write. A new design starts with an empty baseline.
2. **Preview.** Use a working copy. Declare allowed files, objects, nets and fields. Show the requested delta, incidental changes, outstanding checks and a preview digest. A preview is not an approval.
3. **Check.** For a schematic, run the [six preview checks](research/kicad-kit.md#schematic-preview) and the re-save check. Compare against expected intent, not just the previous file. For a PCB, compare geometry, placement locks, connectivity and individual violations. Distinguish new, fixed, unchanged and excluded findings.
4. **Apply.** A person or agent may explicitly request a draft edit bound to the preview digest. Recheck current hashes, policy and locks. Reject a changed preview. A design edit creates a draft. It cannot grant release authority.
5. **Recover.** Use a journal and a checkpoint for multi-file updates. On interruption, restore only files known to belong to this transaction. If ownership is uncertain, stop, preserve evidence and require review. Never reset the user's repository. Preview an explicit restore and preserve the displaced revision first.

A semantic diff matches symbols by persistent identity and nets by sets of connected pins. Re-annotation is not rewiring. A renamed power rail can still change its constraints. A hand-moved block remains pinned. An electrical edit in KiCad requires reconciliation with the source before regeneration.

## Phase handoff and approval

Phase 1 publishes a versioned manifest with the following references and content hashes:

- Design revision, original requirements, normalized graph, part records, imported audits, pinned trust policy, libraries, sheets and project settings.
- Engineering assumptions, fabrication profile, stackup, net assignments, hard limits and placement relationships.
- Test cases, model versions, evidence, unresolved checks, exceptions and review drawings.

Hash the unmarked review content. Add the digest and [draft markings](specs/2026-12-17-copperline.md#drafts-and-decisions) to presentation copies only. Verify their underlying content against the manifest before review.

Bind the human decision to that manifest, the approval type and the reviewer's identity. Keep the decision outside the hashed payload. The agent cannot issue approvals or select its own reviewer identity. A trusted human interface must show the same digest and scope the engine verifies. Reject copied, expired or superseded decisions.

A changed input invalidates dependent results and downstream approvals. A rollback restores files, not authority. Reopening a review does not restore files. An updated price alone does not change connectivity. A substituted part changes the design. Preserve historical decisions and their reasons in both cases.

## Proposed CLI and MCP contract

| Operation | Purpose |
| --- | --- |
| `inspect` | Read a part, net, block, rule, evidence item, revision diff, decision queue or KiCad compatibility report. |
| `suggest` | Compare reviewed reference circuits and parts against requirement IDs without modifying the project. |
| `qualify` | Compare a candidate KiCad profile with the current profile on isolated fixtures. Never promote a build or migrate a project. |
| `upgrade` | Preview a selected KiCad target on a copy. Adopt only a verified copy with explicit confirmation. Never install software. |
| `eval` | Preview structured input or apply a matching preview. Never evaluate TSX or shell code in C. |
| `check` | Select ERC, netlist, readability, parts, constraints, simulation, DRC, release or all applicable checks. |
| `place` | Preview or apply a placement by purpose or exact position in Phase 2. |
| `route` | Preview a bounded routing change in Phase 2. |
| `export` | Generate review files or publish an approved staged package. |
| `tx` | List, create or preview restoration of checkpoints. Require human confirmation for restoration. |

Use short summaries and stable finding IDs. Provide full evidence by reference. Return `ok`, `complete`, `summary`, `changed`, `checks`, `checkpoint` and an error category when relevant. `ok` means the requested operation succeeded, not that a design has approval. `complete` describes the requested output set. For a manifest, report its digest, computed `authority` and pending decisions with their effects. A successful draft may contain NOT CHECKED results.

Preserve distinct CLI exits: `0` success, `1` internal error, `2` input, `3` failed design or approval gate, `4` scope or stale preview, `5` external tool failure, `6` timeout, `7` environment. Map external exit codes explicitly. Reject malformed, missing, stale or truncated reports even when a tool exits successfully.

## Copperline Critical C11

Apply the project [Safety-critical policy](../.clang-tidy) to owned code. The build target remains Desktop. Use strict ISO C11 without extensions for the portable core. Isolate platform-specific calls. Apply the Power of Ten, CERT C guidance and MISRA-informed manual review. No recursion, variable-length arrays or unbounded input scans. No dynamic allocation on critical paths after initialization. Document resource budgets, ownership, maximum nesting and error recovery. Keep release validation active. Record reviewed exceptions and tests. No compliance claim follows from a clean analyzer run.

## Verification on GitHub-hosted runners

The [workflow](../.github/workflows/verify.yml) runs only on GitHub-hosted runners with read-only repository permissions. The four `acceptance` jobs check the exact candidate revision on `ubuntu-24.04`: each one installs pinned KiCad 10.0.9, builds and installs the production CLI outside the source and build trees, and runs one part of the named CTest cases. The `production` job joins the parts, and it requires the revision-bound [production evidence gate](../.github/checks/production-evidence.cmake). `Copperline required checks` depends on `portable`, `engine`, `macos`, `msvc`, `windows`, `engineering`, `measurement`, `coverage`, `acceptance`, `production` and `authoring`. The `authoring` job tests the optional [tscircuit adapter](tscircuit-adapter.md) with real isolation. The `engine` job builds and tests the owned engine for Linux GCC and Clang in Debug and Release with warnings as errors. The `macos` job does the same for Apple Clang, and the `msvc` job for MSVC. [One script](../.github/checks/test-parts.cmake) divides the tests of all these jobs. The `engineering` matrix also runs owned-engine checks: `engine-static-*` (Safety-critical clang-tidy and Cppcheck, each source in one part), `engine-sanitize-*` (ASan plus UBSan, each test in one part), `engine-tsan-*` (explicit not-applicable detection or TSan, each test in one part), and `engine-fuzz-*` (bounded parser AFL++ runs, each mode in one part). `verify-real-kicad` also runs `engine-qualify.sh` (redistributable-fixture comparison evidence). The two `measurement` jobs run the tests with coverage, each with one of the same two parts, and the `coverage` job merges their profiles and applies the reviewed baseline and the line/branch thresholds. The workflow also checks the bundled verifier and loads the experimental programs separately in `.ci-fixture/` at revision `37a5dfb`; prototype and verifier results cannot substitute for production evidence. Local work uses the [functional profile](specs/2026-12-17-verification-profile.md), plus KiCad trials and visual inspection when applicable. Require all mandatory jobs on the reviewed revision and human review before merge. Use read-only repository permissions and synthetic or redistributable fixtures. Never require supplier credentials or private boards for pull requests. The `engine-handoff-and-simulate` job of this matrix installs OpenModelica and runs `engine-simulate-system.sh`: it builds the engine and runs the adapter and the installed command `copperline simulate system` with the real `omc`, without a network. See [system simulation](system-simulation.md#tests).

The prototype checks three C programs. They include the build matrix, Linux static analysis and sanitizers, Windows ASan, coverage, bounded AFL++ runs, a cold importer comparison and the three-sheet KiCad 10.0.9 trial. The pinned prototype accepts only 10.0.8, so `.github/checks/kicad.ps1` changes that value to 10.0.9 in the disposable checkout of the Windows job. The simulator job checks two reference dividers with ngspice and OpenModelica. These dividers do not use the engine. Its other step tests the OpenModelica adapter of the engine. Actions and the KiCad installer are pinned. OS packages come from the configured repositories and can change.

The initial per-file floors are 75% line and 55% branch coverage. The cold importer comparison uses 240 groups on the same runner with the same compiler and fixture. Each group runs the baseline (`bd0a222`), the same baseline binary as a control, and the candidate. The run ID seeds a shuffle with equal counts of all six orders. The Linux timer measures cold launch through child exit with file input. Record child CPU time and outer harness time separately. The gate rejects output changes, native median or p95 above 125% of baseline plus 1 ms, and peak RSS more than 1 MiB above baseline. The control must meet the same limits in both directions. An unstable control blocks the run. These are provisional prototype limits, not release budgets. Review them against hosted results. Do not claim a speedup from this test.

**Production foundation evidence.** Script-mode CMake helpers set CMP0054 NEW so quoted literals remain literals on CMake 3.x and 4.x, and the Windows revision-guard proof clears the expected negative child exit status for the Actions pwsh wrapper without hiding real failures. The hosted fuzz prerequisite sets `kernel.core_pattern=core` only on a disposable GitHub-hosted runner and verifies the readback. The tested KiCad build list is versioned data in [profiles/kicad-10-builds.json](../profiles/kicad-10-builds.json), validated at configure time and compiled into the engine; a reviewed compatible patch joins the list by data change alone after qualification. The reviewed [coverage baseline](../engine/coverage-baseline.json) records unchanged owned-engine total/per-file line and branch thresholds plus a compact normalized snapshot of a Clang 18.1.3 reference export, measured in a local Ubuntu 24.04 container and not on a hosted runner, with bound provenance and per-source manifest. Fresh measurements must meet the thresholds, manifest and integrity checks regardless of compiler mapping or revision changes; exact count reconciliation runs against the bound reference export and provenance log. Missing thresholds, missing or zero measurements, stale baselines and below-threshold results fail the coverage gate. Qualification fixtures are pinned by content hash in [fixtures/qualification.json](../fixtures/qualification.json); the [comparison harness](../.github/checks/qualify.cmake) and gate run current and candidate profiles in separate workspaces and record exact builds, installer hashes, fingerprints and per-operation results, with promotion always `none`. The [workflow policy check](../engine/tests/case_workflow_policy.cmake) enforces hosted runners, pinned actions, read-only permissions, no secrets and retained diagnostic uploads. The [manual review record](manual-review-c11.md) documents Power of Ten, CERT C and MISRA-informed review without claiming certification; human review remains required. Evidence runners reject dirty working trees and revision mismatches and record the commit revision and tree hash so retained results belong to the exact run. Prototype thresholds are not production thresholds, and a successful version probe never promotes a candidate build.

**Production contract.** Add the following evidence as the corresponding features enter scope. Passing the foundation workflow does not satisfy the production contract.

| Job | Required evidence |
| --- | --- |
| Portable build | Linux GCC and Clang, Windows MSVC and macOS Apple Clang. Warnings are errors. Test debug and release behaviour. |
| Installed command tests | Build and test the installed CLI and MCP operations. Assert reports, exit status, expected files and prohibited side effects. Fail on zero tests or missing mandatory cases. |
| Static and manual review | clang-tidy with the Safety-critical policy and Cppcheck. Require a human review record for safety rules that the tools cannot prove. |
| Runtime diagnostics | ASan and UBSan together on a supported host. Use a separate TSan job for threaded code. Exercise resource exhaustion and interrupted writes. |
| Fuzzing and coverage | Bound pull-request fuzz runs for each parser and importer. Replay saved failures. Enforce reviewed line and branch coverage thresholds. Missing thresholds or measurements cannot pass. |
| Phase 1 integration | Real pinned KiCad ERC, export and re-save checks. Real ngspice and OpenModelica runs with known pass and fail cases. Replay offline part records. Test [S1–S16, K1–K6 and A1–A3](specs/2026-12-17-copperline.md#acceptance-tests). Automate the measurable checks in [H1–H9](specs/schematic-editing.md#acceptance-tests-for-phase-1). Test H10 separately on supported editor profiles. Do not require a plugin or prerelease build for the engine suite. Record human review results separately. |
| Performance | Compare optimized native latency, peak memory and expected results against the base revision. Retain the fixture hash, compiler, flags and raw samples. |
| Phase 2 integration | Add real routing, zone refill, DRC, parity, staging and failure tests B1–B4 when Phase 2 enters scope. Phase 1 must not require a router. |

Publish diagnostic logs and machine-readable results even on failure. Check that results belong to the current run. A skipped mandatory check blocks merge. CI verifies software behaviour, not real board performance or human approval. Establish numeric budgets, coverage limits and exact tool pins from the first measured fixture set before enabling the corresponding release gate.
