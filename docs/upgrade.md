# Upgrade a project to a newer KiCad

`copperline upgrade` moves a project to a newer KiCad that is installed on the computer. It makes a preview first. A second command makes the upgraded copy. The original project does not change.

```sh
copperline upgrade my-amp
```

Read `summary` in the report. If it says "No design change", run the command in `next`:

```sh
copperline upgrade my-amp --adopt <digest>
```

The upgraded project is in `my-amp-kicad-<version>`. Continue there. To go back, run:

```sh
copperline upgrade my-amp-kicad-<version> --back
```

Copperline finds the installed KiCad builds and uses the newest one that it supports. It does not install KiCad and does not change a setting of KiCad or of the computer.

**Install the new KiCad next to the old one if you can.** The old one reads the original for the comparison. If the installer replaces the old KiCad, first run `copperline upgrade my-amp` with the old one. The report gives a command that keeps the evidence next to the project. The upgrade then finds it.

**The upgraded copy has no approval.** Each approval of the original is for the original files and the old KiCad. A digest and `--reviewed` do not show who confirmed the preview.

## What each answer means

| `state` | Exit | Next step |
| --- | ---: | --- |
| `ready_for_confirmation` | 0 | Nothing in the design changed. Run the command in `next`. |
| `needs_review` | 3 | No electrical change, but a person must look at `comparison.differences`, or the project has no recorded KiCad. If they are correct, run the command in `next`. It has `--reviewed`. |
| `blocked` | 3 to 6 | The upgrade changes the design, or the comparison is not complete. This preview cannot be adopted. `summary` and `error` give the cause. |
| `up_to_date` | 0 | The project already has the newest supported build. |
| `adopted` | 0 | The upgraded copy is in `output`. |
| `original_ready` | 0 | The original is in `original`, and its KiCad read it. |

## Options

```sh
copperline upgrade <project> [--to <version>[+<commit>]] [--evidence <file>] [--preview <new-directory>]
copperline upgrade <project> --adopt <digest> [--reviewed] [--preview <directory>] [--output <new-directory>]
copperline upgrade <copy> --back
```

| Option | Meaning |
| --- | --- |
| `--to` | Another target, for example `10.0.9` or `10.0.9+1a2b3c4d`. The commit can be its first 4 characters or more. An older target than the recorded build is refused. |
| `--evidence` | A file of `copperline generate expectation --project <project>` that the recorded build wrote. |
| `--preview` | Another directory for the preview. The default is `<project>.copperline-upgrade`. |
| `--output` | Another directory for the upgraded copy. The default is `<project>-kicad-<version>`. |
| `--reviewed` | A person looked at the differences of a `needs_review` preview. |

`KICAD_CLI`, `KICAD_SHARE` and `COPPERLINE_KICAD_TIMEOUT_MS` are the settings of [the inspection CLI](inspect-cli.md). For equal versions, the recorded build is first, and then the one of `KICAD_CLI`.

## The preview

The preview directory has a first file that says what it is (`README.txt`), the staged project (`project/`), the evidence of the old KiCad (`evidence.json`), the complete report (`report.json`) and the binding (`preview.json`). The report shows both toolchains, the changes of file formats and libraries, each changed file, the numbers of the comparison, the new and removed findings, and the approvals that do not apply to the copy. `check` in `report.json` is the full result of [`check upgrade`](schematic-check.md).

`affected_approvals` first has four fixed kinds of statements about the original that do not go to the copy. Then it has one object for each review next to the project, with the decisions and results that the new KiCad makes obsolete and those that stay ([format](review.md#affected-decisions)). `summary` has the [numbers of the decisions](review.md#affected-decisions) that become obsolete or apply again. When the summary is too long, the text about the comparison becomes shorter, but these numbers stay. A patch without a changed design file changes only `toolchain`. A review that cannot be read is in the list with its `problem`, and it does not stop the preview.

The copy gets no review and no decision, also not one that is `unchanged`: a review is for the project that it names.

A new preview replaces an old one at the default place. Copperline replaces only a directory that it made. It refuses other files, a link, and a preview with a changed or open staged project.

An update with the same file formats and libraries rewrites no design file: `changes.rewritten_files` is 0, and only `copperline-toolchain.json` changes.

The comparison ignores the version of KiCad in the drawing sheet, because each build writes another text there.

If a newer KiCad is installed that this Copperline release is not tested with, `summary` names it and the newest supported one. Copperline never uses the untested build. You can use it outside Copperline.

## The adoption

The digest is a SHA-256 of: the source files, the reviews of the project with their decisions and inputs, both toolchains with their library fingerprints, the target, the evidence, the staged files, the report and the state. `--adopt` computes each of them again. It refuses with one reason:

| `error.reason` | Cause |
| --- | --- |
| `digest_mismatch` | The digest is of another preview. |
| `stale_preview` | A file of the project changed after the preview, or a review of the project, its history or one of its files. A waiver that ended after the preview has the same effect. |
| `preview_changed` | A file of the preview changed. |
| `preview_incomplete`, `missing_preview` | A command stopped before the end, or there is no preview. |
| `toolchain_changed` | A build of the preview is not installed, or has other libraries. |
| `transaction_pending` | An earlier change of the project is not complete: it was interrupted, or it still runs. Recover it first with [`copperline tx`](transactions.md). This also stops a preview. |
| `preview_open` | A KiCad editor has the project of the preview open. |
| `project_open` | A KiCad editor has the project open. This also stops a preview. |
| `temporary_in_project` | `TMPDIR`, or `TEMP` and `TMP` on Windows, names a directory in the project. This also stops a preview. |
| `upgrade_blocked` | The comparison is not complete, or it found a change of the design. |
| `review_not_confirmed` | A `needs_review` preview without `--reviewed`. |
| `board_incompatible` | A board has another format than the target, or the schematic needs a conversion. The preview gives this reason. |
| `preview_exists`, `preview_in_use` | The place of the preview has other files, or the old preview was changed or is damaged, or somebody has it open. |
| `destination_exists`, `staging_exists` | The output exists, or a stopped adoption left its directory. The report names it. |

The copy gets its name in one step after all checks. A stopped command never leaves a partial project at that name. The copy has `copperline-toolchain.json` for the target, and `copperline-upgrade.json` with the relative path and the digest of the original, both toolchains and the digest of the preview.

Local files of the KiCad window (`.kicad_prl`, lock files, `fp-info-cache`, `<project>-backups/*.zip`) are not in the digests. The history of a project (`.history` of KiCad, and `.git`) is not in the digests, and the copy does not have it. It stays in the original. A sheet with such a name is refused (`unsupported_sheet_name`).

## The way back

`--back` finds the original through `copperline-upgrade.json`. It compares the digest, looks for the recorded build with the same libraries, and reads a private copy of the original with it: the netlist, the electrical rules and the drawing. It changes nothing. The newer copy stays as it is. `newer_copy_has_edits` tells if it has edits that are not in the original. Copperline does not convert a project to an older KiCad and does not restore an approval.

| `error.reason` | Cause |
| --- | --- |
| `original_missing` | The original is not at its place, relative to the copy. |
| `original_changed` | The original has other files than at the upgrade. |
| `original_not_installed`, `original_libraries_changed` | The old KiCad is not installed with the same libraries. |

## Limits

- Both builds must be in the tested profile data. See [the profile data](#older-builds-in-the-profile-data).
- A project with an older file format gets an inspection only. Copperline cannot make evidence with KiCad 9.
- A project without `copperline-toolchain.json` is compared with the target only, because nobody knows which KiCad wrote it. The verdict is `inspection_only` and the state is `needs_review`. The copy records the target, so the next upgrade has a complete comparison.
- The content of a board is not compared.
- `--reviewed` and the digest do not prove who confirmed. They only bind the decision to exact bytes.

## Older builds in the profile data

`version` and `builds` in `profiles/kicad-10-builds.json` are the newest tested release. The optional member `earlier` lists older releases that an upgrade can start from:

```json
"earlier": [ { "version": "10.0.8", "builds": [ "<commit>" ] } ]
```

When you qualify a new release, move the old version there. If you delete it, projects of that release lose their evidence and their way back. The limit is 32 builds in total.

## Tests

| Test | Property |
| --- | --- |
| `unit_upgrade` | The order of versions, relative paths, and refused forms of `copperline-upgrade.json` |
| `installed_upgrade` | The affected decisions of two reviews, and the refusal after each change of a review. Two stubs with invented builds: each step and each refusal, one by one. The original has the same bytes after each command |
| `installed_upgrade_real_kicad` | The pinned KiCad: preview, adoption, and way back. With `COPPERLINE_KICAD_EARLIER_CLI`, also a real upgrade from an older build |

For the real upgrade, configure a test build with profile data that lists both releases. Do not change the profile data of the product for this:

```sh
cmake -S . -B build-two -DCOPPERLINE_KICAD_BUILDS_FILE=<two-releases.json> \
  -DCOPPERLINE_KICAD_CLI=<newer kicad-cli> -DCOPPERLINE_KICAD_EARLIER_CLI=<older kicad-cli>
cmake --build build-two
ctest --test-dir build-two -R installed_upgrade_real_kicad
```
