# Copperline foundation handoff

## Done

- The foundation contains specifications, project agents and verification infrastructure. Production implementation has not started.
- [Phase 1](https://github.com/Gopalzz-work/copperline/issues/1) has 26 sub-issues and 65 blocking relationships. The published issues include symbol selection and upgrade tests.
- [Specification](specs/2026-12-17-copperline.md), [architecture](architecture.md) and [approved drawing style](specs/schematic-editing.md) describe the target.
- [Prototype](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md): C11 import, ordering and spacing with Bun adapters. The TSX trial preserved five parts, 16 pins and six nets across three sheets.
- [Overview](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/OVERVIEW.md) and [component](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/COMPONENTS.md) trials changed copies of two overviews and ten A4 detail sheets. Both netlists matched after re-save.
- The [separate prototype run](https://github.com/Gopalzz-work/copperline/actions/runs/50038065462) passed all 15 jobs at `37a5dfb`. This is fixture evidence only.

## In progress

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

- Windows UCRT64 GCC ASan/UBSan failed while linking CMake's compiler test. Selected WSL sanitizer tests passed, not a full Windows run.
- No other KiCad release, cross-version migration, hardware validation or formal MISRA assessment was verified.
