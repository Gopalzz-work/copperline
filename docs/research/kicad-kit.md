# KiCad kit reuse decisions

Reference: [kicad-claude-kit at d2cb8bd](https://github.com/wkt-work/kicad-claude-kit/tree/d2cb8bd0ef65a46d346e40ed7fdde15ab0dc9fae), local checkout `J:/Gopal/20_Code/claude-tools/claude-kicad-kit`. Paths below start at `plugins/kicad-kit/` unless marked **root**. The reference is the committed tree, not the local edits.

Use the behaviours below as design inputs for the [specification](../specs/2026-12-17-copperline.md). No license for copying the kit's implementation was established. Do not import source, fixtures, catalog records or company data without permission and a license review. Create independent examples. Copperline does not need the kit installed.

## Schematic preview

Adapt the checks in **root** `docs/schematic-writer.md` and `native/src/sheet_verify.c`. Run them against the root sheet so an edit to a child sheet cannot hide a broken connection.

| Check | Copperline acceptance case |
| --- | --- |
| Netlist comparison | Re-annotate R1 without changing its pins. Report a rename. Move one pin to a different net and require an authorized electrical change. |
| ERC comparison | Replace an existing finding with another of the same severity. Flag the new finding even when the count is unchanged. |
| Board parity | With no board, report NOT APPLICABLE. With a board, identify stale pad or net assignments and block board release until resolved. |
| UUID integrity | Reject duplicate identities and the unrequested replacement of existing objects. Permit only declared additions and removals. |
| SVG export | Render the affected sheet and identify the changed block. Refuse a missing or empty render. |
| Review diff | Show a bounded summary and retain the complete change set. An unrelated sheet edit fails the scope check. |

Also test re-saving on a copy with the pinned KiCad version. Reject unexplained rewrites. Check that a no-op round trip preserves bytes. For a new project compare against reviewed intent, not an empty netlist. Include a multi-unit symbol, a T-junction and two instances of one hierarchical sheet. Do not assume the kit's single-unit edit operations can synthesize these cases.

Source examples: `native/src/netdiff.c`, `native/src/sheetdiff.c`, `native/tests/test_sheetdiff.c` and `native/tests/cases/schedit.json`.

## Circuit evidence

| Reference | Adopt | Change for Copperline |
| --- | --- | --- |
| `skills/kicad-reference-circuits/catalog/`, `native/tests/test_catalog.c`, `native/tests/test_instances.c` | Separate a reviewed reference circuit from each installed instance. | Record revision, parameter bounds and pin mapping. Recheck every instance at its actual voltage, load and temperature. |
| `references/datasheets.md`, `native/src/review_sch.c`, `native/src/derating.c` | Link part reviews to local evidence and flag known rating violations. | A populated Datasheet field does not verify a pin or a rating. Require manufacturer evidence and review of the exact package. |
| `native/src/simulate.c`, `native/src/bench_files.c`, `native/tests/test_benches.c` | Restrict test inputs and separate execution status from measurement results. | Map a skipped or absent required test to NOT CHECKED. Add OpenModelica. Do not treat the kit's advisory simulation result as approval. |

## Rules and manufacturing

- **Separate policy from process.** Compare `standards/ftd.json`, `fab-profiles/jlcpcb/profile.json` and `native/src/rules.c`. Keep board-specific voltage limits, current assumptions and derating separate from fabrication capabilities. The kit itself labels its IPC spacing data unverified. Do not copy those numbers as authoritative limits.
- **Test the matrix.** The four `tests/fixtures/rules/` pairs illustrate two layer counts and two copper weights. Create new cases for each supported combination. Compare both project settings and generated `.kicad_dru` rules. Reject an unsupported combination instead of selecting the nearest row.
- **Check finished dimensions.** Record whether the supplier specifies finished hole or tool diameter. Check tolerance, annular ring and connector fit. Keep the supplier's order notes with the reviewed profile. A missing tolerance is not zero.
- **Compare findings, not totals.** See `native/src/gate.c`, `native/src/checks.c` and `tests/fixtures/gate/drc-exclusion.json`. Track excluded items separately. Check courtyards, silk overlaps, edge clearance and unconnected items even if a project hides them. Never treat an exclusion as a waiver.
- **Limit automatic fixes.** See `native/src/item_trim.c` and `native/src/pcb_silk.c`. Preview silk trimming against pads. Verify minimum legibility and polarity marks after the edit. Refuse an edit that exceeds the geometry budget rather than truncating its result.

## Decisions, recovery and tests

| Scenario | Required behaviour | Reference |
| --- | --- | --- |
| The file changes between preview and apply. | Reject the digest. Show the new diff. Never reuse the old authorization. | `references/native.md`, `native/tests/cases/flow_extra_snapshot.json` |
| A reviewer reopens an electrical decision. | Keep the history and user notes. Invalidate affected approvals without reverting design files. | `skills/kicad-project-memory/SKILL.md`, `native/tests/cases/flow_extra_project_memory.json` |
| A user restores an earlier design. | List files to restore or remove, dirty files and locks. Require confirmation and a recovery point. Return the restored revision to review. | `commands/rollback.md`, `native/tests/cases/flow_extra_rollback.json` |
| A tool skips work but an old report exists. | Require a fresh result for the current inputs. Keep the old report as history only. | `skills/orchestrate/checkpoint.md`, `skills/orchestrate/final.md` |
| Tests pass in a checkout but the installed program lacks data. | Exercise installed commands with fresh project directories and verify the presence and absence of side effects. | **root** `docs/adr/0022-native-regression-tests.md` |

## Deliberate differences

- Keep two design phases and three human approvals. Do not adopt the kit's later agent approvals, numbered checkpoint workflow or host-specific ticket system.
- Keep the C11 core and OS separation from **root** `docs/adr/0021-c11-migration.md`. Exclude the Python bridge and workstation paths. Refuse unsupported operations explicitly.
- Use the compiler matrix, analyzer jobs, failure logs and empty-test guard in **root** `.github/workflows/ci.yml` as examples. Require GitHub-hosted runners, add macOS and do not use the kit's optional private runner.
