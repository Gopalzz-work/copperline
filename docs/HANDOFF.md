# Copperline foundation handoff

## Done

- The foundation contains specifications, project agents and verification infrastructure. Production inspection implementation and ticket #3 verification foundations are now in place.
- Read-only `copperline inspect` for KiCad 10 with synthetic fixtures, installed CLI tests and production evidence gate are implemented.
- Ticket #3 verification foundation: versioned tested-build profile data (`profiles/kicad-10-builds.json`) validated at configure time; GitHub-hosted engine matrix for Linux GCC/Clang, macOS Apple Clang and Windows MSVC Debug/Release with warnings as errors; Safety-critical clang-tidy and Cppcheck (`engine-static`); ASan+UBSan (`engine-sanitize`); TSan gate with explicit not-applicable evidence and forced host check (`engine-tsan`); bounded parser fuzz harness, replay corpus and AFL++ job (`engine-fuzz`); reviewed coverage baseline and failure-proof gate (`measurement` and `coverage`); workflow policy proof; qualification comparison harness, fixture manifest, gate and K2 data-only profile evidence (`engine-qualify`); manual Power of Ten/CERT C/MISRA-informed review record (human approval pending).
- Phase 2 ticket #53 (T1): the lossless board reader, byte-exact board copies and one track-width edit are implemented. The board format is data in `profiles/kicad-10-board.json`. See [the board format reference](kicad-board-format.md) for the evidence and for the steps to add a KiCad version.
- Phase 2 ticket #54 (T2): the board index and the questions of `copperline inspect` about parts, pads, nets, layers and objects are implemented. See [questions about a board](kicad-board-format.md#questions-about-a-board) for the answers, the C interface and the measured times.
- [Phase 1](https://github.com/Gopalzz-work/copperline/issues/1) has 26 sub-issues and 65 blocking relationships. The published issues include symbol selection and upgrade tests.
- [Specification](specs/2026-12-17-copperline.md), [architecture](architecture.md) and [approved drawing style](specs/schematic-editing.md) describe the target.
- [Prototype](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md): C11 import, ordering and spacing with Bun adapters. The TSX trial preserved five parts, 16 pins and six nets across three sheets.
- [Overview](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/OVERVIEW.md) and [component](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/COMPONENTS.md) trials changed copies of two overviews and ten A4 detail sheets. Both netlists matched after re-save.
- The [separate prototype run](https://github.com/Gopalzz-work/copperline/actions/runs/50038065462) passed all 15 jobs at `37a5dfb`. This is fixture evidence only.
- Read-only `copperline check part` compares a part record with the installed KiCad libraries for ticket #8. See [part evidence](part-evidence.md).
- `copperline mcp` gives the inspections and checks to an agent for ticket #24. See [MCP server](mcp-server.md). Hosted checks of the exact candidate and human review are pending.
- Read-only `copperline check stock` compares build quantities with one saved stock response for ticket #10. Live JLCPCB lookup is off and nobody verified it. See [stock check](stock-check.md).
- Read-only `copperline check reference` checks the instances of a reference circuit for ticket #11. See [reference circuits](reference-circuits.md). The shipped LM317 circuit needs the review of an engineer. Hosted checks and human review are pending.
- The optional [tscircuit adapter](tscircuit-adapter.md) for ticket #7 builds trusted TSX in isolation on Linux. The evaluation recommends that TSX does not become the default front end. A person must decide.
- Offline `copperline import part` converts a saved datasheets.md response to a draft part record for ticket #9. See [part evidence from datasheets.md](datasheets-md.md). The live check with an account is not done.
- `copperline generate schematic` writes an editable KiCad project from Circuit JSON and part records for ticket #12. See [schematic generation](schematic-generation.md). `engine/src/schem_layout.h` is the boundary for the placement work of #13 and #14. The sheet reader (`sheet_read.h`) finds pin-to-net sets for #16 and #17. The hosted checks of the exact candidate and human review are pending. Edits in earlier sheets are not carried over; that is #17.
- The layout style `detail` and `copperline relayout` give a new sheet and an existing sheet functional groups and aligned channels for ticket #14. See [schematic layout](schematic-layout.md) and [layout change](relayout-cli.md). The hosted checks of the exact candidate and human review are pending.
- Read-only `copperline check rails` checks current budgets, supply ranges, logic levels, back-power paths, connector roles and power sequences from a reviewed rail model for ticket #18. See [rail check](rail-check.md). `engine/src/rail.h` gives the results, the margins and the dependencies of each result for #19, #20, #22, #25 and #26. The hosted checks of the exact candidate and human review are pending.
- `copperline check schematic` and `copperline check upgrade` compare what KiCad reads with a reviewed expectation, or a project with its upgrade, for ticket #16. See [schematic check](schematic-check.md). `check upgrade` gives #17 one summary and the state of the adoption. `kicad_run.h` runs KiCad privately for #20, `snapshot.h` has the parts, pins and nets, and the report has the hashes of the inputs for #25 and #26. The hosted checks of the exact candidate and human review are pending.
- `copperline simulate circuit` runs a reviewed test bench with ngspice for ticket #20. See [circuit simulation](circuit-simulation.md). `sim_result.h` has the runs, the comparison with the limits and the report, and `sim_tool.h` starts a simulator privately, both also for #21. The report has the hashes of the inputs for #25 and #26. There is no MCP tool for it. The hosted checks of the exact candidate and human review are pending.
- `copperline simulate variation` runs a reviewed sensitivity and Monte Carlo study for ticket #23. See [variation study](variation-study.md). It uses the corners, the runs and the evidence of `simulate.h`. `vary.h` has the numbers, the table of the samples and the comparison with an earlier study. There is no MCP tool for it. The hosted checks of the exact candidate and human review are pending.
- `copperline generate review` makes review drawings with a pin index, connector tables and separate electrical and drawing findings for ticket #15. See [review drawings](review-drawings.md). The first [tracing exercise](tracing-exercise.md) of a person found the detail pages hard to read. In the second exercise with new drawings, two of three answers were correct. One answer had a wrong pin and a missing pin. The reader said that this answer was confusing. The wrong pin counts as a fault of the drawing until the human review decides it. Human review is pending.
- The plan can select an overview with functional blocks and traceable paths for ticket #13. See [schematic overview](schematic-overview.md). Hosted checks of the exact candidate and human review are pending.
- `copperline check constraints` and `copperline generate constraints` calculate net classes, widths, clearances and creepage distances, and write the KiCad 10 net classes and custom rules for ticket #22. See [PCB constraints](pcb-constraints.md). `engine/src/pcb.h` gives the results, the obligations and the digest of each result for #25 and #26. The two commands are not MCP tools. The hosted checks of the exact candidate and human review are pending.
- Read-only `copperline check stress` checks derating, tolerances and fault effects from a reviewed stress model for ticket #19. See [stress check](stress-check.md). `engine/src/stress.h` gives the results, the margins and the values with their extremes for #23. The hosted checks of the exact candidate and human review are pending.
- `copperline simulate system` compares a reviewed Modelica model with the requirements in OpenModelica for ticket #21. See [system simulation](system-simulation.md). `sim_result.h`, `sim_report.c` and `sim_tool.h` are shared with the circuit tests of #20, and `system_sim.h` has the rules of a scenario without a program. The tests with OpenModelica run in the `simulate` job. The hosted checks of the exact candidate and human review are pending.
- `copperline eval`, `copperline tx` and `copperline upgrade` change a project in place, recover a change and move a project to a newer KiCad, for ticket #17. See [edits](edits.md), [transactions](transactions.md), [sheet merge](sheet-merge.md) and [upgrade](upgrade.md). `preview_binding.h` holds the members and the digest of a preview for the approvals of #25. `project_tx.h` applies a set of files for each later command that writes to a project.
- `copperline review` shows the requirements matrix and the open decisions, and records approvals, waivers, rejections and reopenings, for ticket #25. See [review](review.md). `review.h` gives #27 the manifest digest and the authority of a revision: a handoff needs `approved`. `authority_ssh.c` is the only method that proves a person.
- `copperline lookup`, `copperline preview` and three MCP tools answer from a warm session for ticket #26. See [fast lookups and previews](native-previews.md) and [benchmark](benchmark.md). `session.h` holds the project between requests, and `toolchain_cache.h` holds the version results of KiCad. An operation that writes, or that runs KiCad, must not use them. The hosted checks of the exact candidate and human review are pending.
- `copperline generate handoff`, `copperline check handoff` and `copperline generate bom` make and examine the package of one revision for ticket #27. See [package a design](package.md). The review file stays the only manifest. `fixtures/panel/package.cmake` makes the complete example. The maintainer signed the package of version 1.0.0: see [the record](release-review.md#record).

## In progress

- Ticket #53 candidate awaits independent review, GitHub-hosted verification on the exact revision and human review. `kicad-cli` proofs (T3) and general edits (T10) are separate tickets.
- Ticket #54 candidate awaits GitHub-hosted verification on the exact revision and human review.
- Ticket #3 candidate awaits independent review, GitHub-hosted verification on the exact revision and human review. Local results do not authorize merge.
- The qualification foundation compares the current profile with a compatible candidate patch using redistributable synthetic toolchain fixtures. Real candidate KiCad release qualification, candidate-watch publication and the KiCad 11 API trial belong to #35; no publication automation or automatic promotion is implemented here.
- The prototype is not a general importer, layout engine or migration tool. Production approvals and provider integration remain planned. Check the [workflow](../.github/workflows/verify.yml) results for the exact revision on GitHub.
- Only the project shortcut belongs in `.pi/prompts/`. Keep `.pi/mcp.json` private and untracked.

## Next

Version 1.0.0 is [published](https://github.com/Gopalzz-work/copperline/releases/tag/v1.0.0) since 31 December 2026: [#190](https://github.com/Gopalzz-work/copperline/pull/190), merge commit `8d059df452fccaef6babc23fa47c0849b8306c0f`, hosted run [52875214502](https://github.com/Gopalzz-work/copperline/actions/runs/52875214502), SHA-256 of `copperline.exe` `172fa0bc4e27481f460d9eaf25cac3deba1dc6f30ff80dcbb47d8af796bd6b54`. [The record](release-review.md#record) has the decisions of the maintainer, and [a comment on #140](https://github.com/Gopalzz-work/copperline/issues/140#issuecomment-8240608315) has the steps. This branch has version 1.0.0 too. The number of the first version with board work is a decision of the maintainer.

These faults are in the published version 1.0.0. They are corrected after it, on the branch that joins version 1.0.0 into Phase 2:

- `generate review` of a project with a missing sheet file did not examine the directory for temporary files. If `TMPDIR` (on Windows `TMP` or `TEMP`) named a directory in the libraries of another KiCad, it made its private copy there and removed it at the end. It also did not stop after an incomplete search.
- `roundtrip` and `generate schematic` started KiCad with such a directory, and `simulate system` made its private directory there. `simulate circuit`, `simulate variation` and `simulate system` accepted an `--output` in the libraries.

[The table of all places](manual-review-c11.md#each-place-that-makes-a-private-directory-and-starts-kicad-or-a-simulator) has the guard of each one. A corrected version for users is a decision of the maintainer.

These items stay open after the release:

1. Some commands that start no simulator do not check if the place of `--output` is in an installed library: [the list](inspect-cli.md#commands-that-need-the-complete-search).
2. No JSON member says that the list `available` is incomplete.
3. [#176](https://github.com/Gopalzz-work/copperline/issues/176).

Work on boards is in [Phase 2](specs/2026-12-22-phase-2-pcb.md). Use [the ticket workflow](../.agents/skills/copperline-spec/SKILL.md) for each ticket, and keep the experimental branch separate.

## Gotchas

- Build from the repository root using [these commands](../README.md#run-the-local-checks). The build target is Desktop. The analyzer policy is Safety-critical.
- Repeated local references require instance paths. The KiCad adapter, not TSX alone, maps physical pins to graphical units.
- The flap example already had 12 ERC errors and five warnings. No new findings does not mean an electrically valid design.
- Private project copies and reports are not in Git. The layout trials also left two A3 carrier sheets unchanged.

## Unverified

- Ticket #53: the board tests ran on Linux only. Windows MSVC and macOS are not verified until the hosted jobs run. The board tests with the real KiCad run on KiCad 10.0.9 only. On Windows, only the user who ran the command can open a board copy. See [access to a copy](kicad-board-format.md#rules-and-limits).
- Ticket #54: the index tests and the time measurements ran on Linux only. The proposed speed limits need a fixed reference machine. The index does not measure copper texts, tables, barcodes, images, dimensions and hatched shapes. It counts them.
- Hosted checks for the ticket #3 candidate must run on GitHub-hosted runners before review or merge. No local run establishes hosted evidence.
- The bounded AFL++ engine fuzz job was not run locally because `afl++` is not installed on the local WSL host; the fuzz harness, replay corpus and `fuzz_replay` CTest ran locally. Hosted `engine-fuzz` remains unverified until GitHub runs it.
- The qualification evidence in this slice uses redistributable synthetic toolchain fixtures. No real candidate KiCad build was available; real candidate qualification is #35 work. The local macOS hosted matrix is unverified locally; Windows MSVC local run is reported separately.
- Windows UCRT64 GCC ASan/UBSan failed while linking CMake's compiler test. Selected WSL sanitizer tests passed, not a full Windows run.
- No other KiCad release, cross-version migration, hardware validation or formal MISRA assessment was verified. The manual review record requires human reviewer acceptance; no certification is claimed.
