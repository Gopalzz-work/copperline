# Copperline foundation handoff

## Done

- The foundation contains specifications, project agents and verification infrastructure. Production inspection implementation and ticket #3 verification foundations are now in place.
- Read-only `copperline inspect` for KiCad 10 with synthetic fixtures, installed CLI tests and production evidence gate are implemented.
- Ticket #3 verification foundation: versioned tested-build profile data (`profiles/kicad-10-builds.json`) validated at configure time; GitHub-hosted engine matrix for Linux GCC/Clang, macOS Apple Clang and Windows MSVC Debug/Release with warnings as errors; Safety-critical clang-tidy and Cppcheck (`engine-static`); ASan+UBSan (`engine-sanitize`); TSan gate with explicit not-applicable evidence and forced host check (`engine-tsan`); bounded parser fuzz harness, replay corpus and AFL++ job (`engine-fuzz`); reviewed coverage baseline and failure-proof gate (`engine-coverage`); workflow policy proof; qualification comparison harness, fixture manifest, gate and K2 data-only profile evidence (`engine-qualify`); manual Power of Ten/CERT C/MISRA-informed review record (human approval pending).
- Phase 2 ticket #53 (T1): the lossless board reader, byte-exact board copies and one track-width edit are implemented. The board format is data in `profiles/kicad-10-board.json`. See [the board format reference](kicad-board-format.md) for the evidence and for the steps to add a KiCad version.
- Phase 2 ticket #54 (T2): the board index and the questions of `copperline inspect` about parts, pads, nets, layers and objects are implemented. See [questions about a board](kicad-board-format.md#questions-about-a-board) for the answers, the C interface and the measured times.
- [Phase 1](https://github.com/Gopalzz-work/copperline/issues/1) has 26 sub-issues and 65 blocking relationships. The published issues include symbol selection and upgrade tests.
- [Specification](specs/2026-12-17-copperline.md), [architecture](architecture.md) and [approved drawing style](specs/schematic-editing.md) describe the target.
- [Prototype](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md): C11 import, ordering and spacing with Bun adapters. The TSX trial preserved five parts, 16 pins and six nets across three sheets.
- [Overview](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/OVERVIEW.md) and [component](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/COMPONENTS.md) trials changed copies of two overviews and ten A4 detail sheets. Both netlists matched after re-save.
- The [separate prototype run](https://github.com/Gopalzz-work/copperline/actions/runs/50038065462) passed all 15 jobs at `37a5dfb`. This is fixture evidence only.

## In progress

- Ticket #53 candidate awaits independent review, GitHub-hosted verification on the exact revision and human review. `kicad-cli` proofs (T3) and general edits (T10) are separate tickets.
- Ticket #54 candidate awaits GitHub-hosted verification on the exact revision and human review.
- Ticket #3 candidate awaits independent review, GitHub-hosted verification on the exact revision and human review. Local results do not authorize merge.
- The qualification foundation compares the current profile with a compatible candidate patch using redistributable synthetic toolchain fixtures. Real candidate KiCad release qualification, candidate-watch publication and the KiCad 11 API trial belong to #35; no publication automation or automatic promotion is implemented here.
- The prototype is not a general importer, layout engine or migration tool. Native symbol fallback, production approvals, simulation adapters and provider integration remain planned. Check the [workflow](../.github/workflows/verify.yml) results for the exact revision on GitHub.
- Only the project shortcut belongs in `.pi/prompts/`. Keep `.pi/mcp.json` private and untracked.

## Next

1. Start from the approved foundation revision on `main`. Keep the experimental branch separate.
2. Use [the ticket workflow](../.agents/skills/copperline-spec/SKILL.md) to start [issue #2](https://github.com/Gopalzz-work/copperline/issues/2), the only unblocked child at handoff. Deliver read-only inspection and KiCad prerequisite checks.
3. Replace the verifier-only host with the production CMake target and test that target in CI. Require `Copperline required checks` and independent review in GitHub rules before merge. The local profile does not require the missing GCC sanitizer libraries.

## Gotchas

- Build from the repository root using [these commands](../README.md#run-the-local-checks). The build target is Desktop. The analyzer policy is Safety-critical.
- Repeated local references require instance paths. The KiCad adapter, not TSX alone, maps physical pins to graphical units.
- The flap example already had 12 ERC errors and five warnings. No new findings does not mean an electrically valid design.
- Private project copies and reports are not in Git. The layout trials also left two A3 carrier sheets unchanged.

## Unverified

- Ticket #53: the board tests ran on Linux only. Windows MSVC and macOS are not verified until the hosted jobs run. The board data is checked against KiCad 10.0.8 only. On Windows, only the user who ran the command can open a board copy. See [access to a copy](kicad-board-format.md#rules-and-limits).
- Ticket #54: the index tests and the time measurements ran on Linux only. The proposed speed limits need a fixed reference machine. The index does not measure copper texts, tables, barcodes, images, dimensions and hatched shapes. It counts them.
- Hosted checks for the ticket #3 candidate must run on GitHub-hosted runners before review or merge. No local run establishes hosted evidence.
- The bounded AFL++ engine fuzz job was not run locally because `afl++` is not installed on the local WSL host; the fuzz harness, replay corpus and `fuzz_replay` CTest ran locally. Hosted `engine-fuzz` remains unverified until GitHub runs it.
- The qualification evidence in this slice uses redistributable synthetic toolchain fixtures. No real candidate KiCad build was available; real candidate qualification is #35 work. The local macOS hosted matrix is unverified locally; Windows MSVC local run is reported separately.
- Windows UCRT64 GCC ASan/UBSan failed while linking CMake's compiler test. Selected WSL sanitizer tests passed, not a full Windows run.
- No other KiCad release, cross-version migration, hardware validation or formal MISRA assessment was verified. The manual review record requires human reviewer acceptance; no certification is claimed.
