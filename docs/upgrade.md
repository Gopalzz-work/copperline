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

If you already saved the project in a newer KiCad, the first command [explains the two choices](#a-newer-kicad-saved-the-project).

Copperline finds the installed KiCad builds and uses the newest one that it supports. It does not install KiCad and does not change a setting of KiCad or of the computer.

**Install the new KiCad next to the old one if you can.** The old one reads the original for the comparison. If the installer replaces the old KiCad, first run `copperline upgrade my-amp` with the old one. The report gives a command that keeps the evidence next to the project. The upgrade then finds it.

**The upgraded copy has no approval.** Each approval of the original is for the original files and the old KiCad. A digest and `--reviewed` do not show who confirmed the preview.

## What each answer means

| `state` | Exit | Next step |
| --- | ---: | --- |
| `ready_for_confirmation` | 0 | Nothing in the design changed, and the project has no [board](#the-board), or its comparison is complete and has no difference. Run the command in `next`. |
| `needs_review` | 3 | No electrical change, but a person must look at `comparison.differences`, `board.differences` or `board.unexamined_checks`, or the project has no recorded KiCad. This is the usual answer for a project with a board. If the report is correct, run the command in `next`. It has `--reviewed`. |
| `blocked` | 3 to 6 | The upgrade changes the design, the comparison is not complete, or the new KiCad cannot check the board or its custom rules. This preview cannot be adopted. `summary` and `error` give the cause. |
| `up_to_date` | 0 | The project already has the newest supported build. |
| `adopted` | 0 | The upgraded copy is in `output`. |
| `original_ready` | 0 | The original or the last good revision is in `original`, and its KiCad read it. |
| `newer_project` | 4 | A newer KiCad saved the project. Nothing changed. `saved_by_newer_kicad` has [both choices](#a-newer-kicad-saved-the-project). |

## Options

```sh
copperline upgrade <project> [--to <version>[+<commit>]] [--evidence <file>] [--preview <new-directory>]
copperline upgrade <project> --adopt <digest> [--reviewed] [--preview <directory>] [--output <new-directory>]
copperline upgrade <copy> --back
copperline upgrade <project> --back --from <directory>
```

| Option | Meaning |
| --- | --- |
| `--to` | Another target, for example `10.0.9` or `10.0.9+1a2b3c4d`. The commit can be its first 4 characters or more. An older target than the recorded build is refused. |
| `--evidence` | A file of `copperline generate expectation --project <project>` that the recorded build wrote. |
| `--preview` | Another directory for the preview. The default is `<project>.copperline-upgrade`. |
| `--output` | Another directory for the upgraded copy. The default is `<project>-kicad-<version>`. |
| `--from` | The directory of the last good revision, after a newer KiCad saved the project. Only with `--back`. |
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

## The board

If the project has a board with its own name, the old KiCad does the [board check](board-proof.md) on the original, and the new KiCad does it on the staged copy. Both use the design rules of the project and its custom rules. `board` in the report has the result:

| Member | Meaning |
| --- | --- |
| `before`, `after` | The verdict of the board check with each KiCad, or `null` if there is none. A `fail` in both does not stop the upgrade, because it is not from the upgrade. |
| `compared` | Both KiCad builds examined the board. |
| `complete` | `true` only if each check, mandatory or not, shows in both builds that it examined all its objects, or if the project itself ignores the check. A new check or a new state counts as a gap. A text that KiCad did not read as in the project (`place_text`, `variant_text`, `environment_variable`) also makes it `false`. A difference can then be missing. |
| `unexamined_checks` | Each check that is the reason for `complete: false`, with the [reason](#checks-without-a-complete-result) of the old (`before`) and the new KiCad (`after`). |
| `ignored_checks` | The checks that have the severity `ignore` in the project and that both builds ignored. A person decided this. They do not make `complete` `false`, but no KiCad did them. |
| `findings` | The numbers of `same`, `changed`, `new`, `resolved` and `unknown` findings. A finding is the same if its check, its objects, its text and its severity are equal, and if both builds show it or both hide it. |
| `new_problems` | The reasons against a proof that only the new KiCad has, for example a check that did not run. |
| `differences` | The first 16 reasons and findings: the check, the text of KiCad and the UUIDs of the first two objects. A text with 512 bytes or more is left out. `change` is `same` for a reason that makes the comparison incomplete in both builds, and `not_compared` if only the new KiCad examined the board. `footprint` names a footprint whose library only one build lacks. `check_state` is a check that examined all its objects in both builds, but not the same ones: `state_before` and `state_after` are different, for example because only the new KiCad fills no zone. This also needs a review. `severity_before` and `severity_after` are `hidden` if a weaker rule or a local value hides the finding in this build only. |
| `differences_cut` | `true`: there are more than 16 differences, and the list has only the first ones. The numbers in `findings` are complete. |
| `error` | Why one KiCad did not examine the board. |

| Result | `state` |
| --- | --- |
| The same findings, and no new problem | Has no effect on the state |
| Any difference, also a finding that is gone, or `complete` is `false` | `needs_review` |
| Only the new KiCad examined the board, because the old one is not known or its check failed | `needs_review` |
| Copperline refuses the project or its rules for the board check, for example because of a drawing sheet outside the project | `needs_review` |
| The new KiCad did not examine the board because of a failure or a time limit, or only the old one examined it | `blocked` |
| The new KiCad does not apply the custom rules. If the old one also does not, the rules file has an error, and the state is `needs_review` | `blocked` |

A finding that is gone also needs a look, because a rule can have no effect in the new KiCad.

A check that is not mandatory can be off in one build only, for example because its default changed. It then finds nothing there. `differences` has it with the `kind` `check_ignored`: `change` is `new` if only the new KiCad ignores it, and `resolved` if only the old one did.

### Checks without a complete result

| `before`, `after` | Meaning |
| --- | --- |
| `examined`, `no_objects`, `no_rule` | Complete in this build: the check examined all its objects, the board has none, or KiCad does it only with a custom rule and there is none. |
| `not_shown` | KiCad does not say if it examined an object. |
| `objects_left_out` | KiCad does not examine some objects of the board, for example a slot or a footprint without a courtyard. |
| `library_missing` | KiCad did not find the library of a footprint, or it does not say so because the project ignores `lib_footprint_issues`. The severity of the check has no effect. |
| `list_cut` | The list of KiCad ends before the last finding. |
| `not_proven` | A rule is not applied or not understood, or Copperline cannot prove the strictest limit. |
| `ignored` | The check is off in this build, but the project does not ignore it, or the other build did it. |
| `unknown_check`, `unknown` | Copperline does not know the check, or this build does not have it. The check can be in the report of a stricter check only. |

**A project with a board usually needs a review.** KiCad 10 never says what 16 of its checks examined, for example `silk_overlap`, `text_height` and `connection_width`, and it ignores 5 more by default. These are `not_shown` or `ignored` also for a correct board. Only a project that ignores all of them itself can be `ready_for_confirmation`. `summary` therefore first says what is different between the two builds: findings, checks with another reason, and footprints that only one build does not find. "No difference found" is not proof that there is none. **Where both builds have a reason of this table, a difference can be missing, also if the reasons are equal.** Look at these parts in KiCad if they are important for the board.

If the project ignores the checks of its libraries, KiCad does not say that a library is missing. Copperline then looks for each footprint of the board in the libraries of both builds. `differences` names a footprint that only one build does not have (`library_missing`). `libraries_not_read` says that Copperline could not read a library table or a footprint name, for example a name with more than 191 characters, or that more than 64 footprints have no library. Its `change` is `same` if both builds have this gap.

A board with another name has no project settings, so it is only copied, and `not_checked` has the code `board`. The report of `--adopt` also has this code, because the adoption does not examine the board again. The board check with two builds needs more time. For a large board, set `COPPERLINE_KICAD_TIMEOUT_MS`.

The copy has the same obligations, custom rules and locks, because no design file changes. A waiver of a [layout obligation](layout-obligations.md) is for one board and one KiCad, so it does not apply to the copy.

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
| `temporary_in_project` | `TMPDIR`, `TMP` or `TEMP` names a directory in the project. This also stops a preview. |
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

## A newer KiCad saved the project

KiCad converts a project when it saves it, and an older KiCad cannot read the result. If somebody did this before an upgrade in Copperline, `copperline upgrade <project>` says so, also when no supported KiCad is installed. It changes nothing.

`saved_by_newer_kicad` has the newer version, each newer file with its format and the supported format (the first 16, and `total`), and the `choices`:

| `choice` | What happens |
| --- | --- |
| `keep_new_files` | Keep the project as it is, and use it with the newer KiCad. `available` is `false`, because this Copperline release cannot check the files. After a release supports that KiCad, the same command makes the checks. |
| `last_good_revision` | Go back. The new files stay, so no work is lost. Work that was done in the newer KiCad is not in the old revision. |
| `upgrade_original` | Only for a copy that `--adopt` made: open its original. It has **none of the work since the upgrade**, so use it only if there is no later revision. `available` is `false` if the original moved or changed. |

To go back, first get the last good revision in its own directory. `earlier_revisions` names the places that can have one:

| `kind` | How to get it |
| --- | --- |
| `git` | `git worktree add ../amp-good <commit>` |
| `kicad_backup` | Unpack the last archive from before the newer KiCad in a new directory. |
| `kicad_history` | Restore an earlier state in KiCad, on a copy of the project. |

Then run:

```sh
copperline upgrade amp --back --from amp-good
```

Copperline checks that the directory is an earlier revision of the same project, opens a private copy with its recorded KiCad, and shows the directory in `original`. It changes neither directory.

| `error.reason` | Cause |
| --- | --- |
| `saved_by_newer_kicad` | A sheet of the design or the board of the project has a newer format than this release supports. A newer library or another newer board gives this reason when an upgrade must copy it. `recovery` then tells what to do if the design does not use the file. |
| `missing_sheet` | The project has no schematic. An upgrade needs one, so this is the answer also when the board is newer. `copperline inspect <board.kicad_pcb>` shows the format of the board. |
| `not_newer` | The project has no file with a newer format, so `--from` has no use. |
| `newer_revision` | The design, the board or a library in the directory of `--from` is also newer. |
| `other_project`, `same_directory` | The directory has another project name or another root sheet, or it is the project itself. |

**What still works with the new files:** `copperline inspect <board.kicad_pcb>` and `copperline roundtrip` can read and copy a board if its format is in [the board format data](kicad-board-format.md). No command can read a newer schematic, or edit, check or calculate the newer files.

A newer sheet that the design does not use has no effect. An upgrade copies all libraries and boards of the project, so a newer one stops it, also when the design does not use the file. Remove such a file from a copy of the project and upgrade that copy. If a board of an older format stops the upgrade first, the report names only that board. If the project also has a library that is too old or malformed, the report names the newer files first. A patch such as 10.0.8 to 10.0.9 keeps the file formats, so it has no effect here: the normal upgrade compares the files.

## Limits

- **KiCad 11 is read-only.** On 2026-12-23, its newest version is release candidate 1. Copperline can read and copy its boards. It cannot answer a question about them, edit them, or read its schematics. An upgrade of a project to KiCad 11 is not possible before a Copperline release supports the stable version.

- Both builds must be in the tested profile data. See [the profile data](#older-builds-in-the-profile-data).
- A project with an older file format gets an inspection only. Copperline cannot make evidence with KiCad 9.
- A project without `copperline-toolchain.json` is compared with the target only, because nobody knows which KiCad wrote it. The verdict is `inspection_only` and the state is `needs_review`. The copy records the target, so the next upgrade has a complete comparison.
- The board check compares the findings of KiCad. It does not compare the picture of the board or the fabrication files. A build of Copperline without the board commands does not check the board, and `not_checked` then has the code `board`.
- The [budgets of the round trip](roundtrip-cli.md#budgets) apply: 16 MiB for each file and 64 MiB for all files, with the boards. A project with a larger board is refused with `limit_exceeded`. The error names the file and its size, and the earlier preview stays.
- `--reviewed` and the digest do not prove who confirmed. They only bind the decision to exact bytes.

## A new KiCad version

**A patch** needs only data. Change `version` and `builds` in `profiles/kicad-10-builds.json`, and move the old version to [`earlier`](#older-builds-in-the-profile-data). `installed_upgrade` proves this: its program has other builds in the data and the same C code.

**A new major version** needs these steps:

1. Add its [board format](kicad-board-format.md#add-a-kicad-version). This is possible with a release candidate. The board is read-only.
2. After the stable release, add the schematic, symbol and footprint formats to the KiCad adapter, qualify the build, and add the writer of the board format.
3. Look at each name in the list of `engine/tests/case_versions_names.cmake`. `kicad_library.c`, `kicad_run.c`, `schem_write.c` and `schem_generate.c` use the version in their behaviour. The other names are texts.

Only `kicad_adapter.c`, `kicad_adapter.h` and the data in `profiles/` can name a KiCad version or format. `unit_versions_names` fails if other code in `engine/src` names one. It does not count comments. The names from before this rule are in a list in the test. The list is exact: a new name fails, and a removed name needs a shorter list. The test reads the text of the code. It cannot find a version that the code calculates or joins from parts, a version that does not follow the name directly, as in "version 11 of KiCad" or "KiCad >= 11", a format directly after a letter, as in "v20261031", or a plain number such as `major >= 11`. A review must look for these.

**Release candidates.** `.github/workflows/kicad-candidate.yml` runs each week from `main`. The newest release candidate saves all board fixtures, and Copperline reads the results. The check fails for a new item, a new format number, or when the major version is stable. If there are no packages for the next major version, the run passes with the warning "Not checked". It only reports: it changes no file, issue or branch. To run it with an installed release candidate:

```sh
COPPERLINE_CANDIDATE_CLI=<kicad-cli> .github/checks/kicad-candidate.sh build/engine/copperline
```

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
| `installed_upgrade` | The affected decisions of two reviews, and the refusal after each change of a review. Two stubs with invented builds: each step and each refusal, one by one. The original has the same bytes after each command. A project that a newer KiCad saved: the explanation, both choices, and the way back to a given revision |
| `installed_versions_upgrade` | Two stubs with a board: the same, new, resolved and changed findings, a cut list, the adoption and the way back, a second board, and a board that is too large |
| `installed_versions_upgrade_gaps` | The same stubs: reasons for an incomplete comparison, and a missing library with each severity |
| `installed_versions_upgrade_checks` | The same stubs: a finding or a check that only one build hides or ignores, checks that the project ignores, an ordinary project, rules that the new KiCad does not apply, and a KiCad that cannot check the board |
| `unit_versions_board_checks` | Each check of the board check, each of its states and some unknown ones, in the old, the new and both builds: only the states above are complete |
| `installed_versions_upgrade_real` | The pinned KiCad with a board: each custom rule still finds its planted violation after the upgrade, the lock and the obligations stay, and the way back keeps an edited copy. With the environment variable `COPPERLINE_KICAD_EARLIER_CLI`, also a real upgrade from an older build. **Without it, the test passes without this step**, and its last line says `NOT TESTED: two builds`. It is not a skipped test, because `check-junit.cmake` refuses each report with a skipped case |
| `installed_versions_board` | Each KiCad 11 board is read and copied, and each question about it is refused |
| `unit_versions_names` | Only the KiCad adapter names a KiCad version |
| `unit_versions_workflow` | The weekly check has no right to write, no secret and no other trigger |
| `kicad-candidate-test.sh` | The weekly check fails for each wrong result of a stub. It runs before each weekly check, not in CTest |
| `installed_upgrade_real_kicad` | The pinned KiCad: preview, adoption, and way back. With `COPPERLINE_KICAD_EARLIER_CLI`, also a real upgrade from an older build |

The profile data must list both releases. The data of the product has KiCad 10.0.9 and 10.0.8. For another pair, give a test build its own data with `-DCOPPERLINE_KICAD_BUILDS_FILE=<two-releases.json>`:

```sh
cmake -S . -B build-two \
  -DCOPPERLINE_KICAD_CLI=<newer kicad-cli> -DCOPPERLINE_KICAD_EARLIER_CLI=<older kicad-cli>
cmake --build build-two
COPPERLINE_KICAD_EARLIER_CLI=<older kicad-cli> \
  ctest --test-dir build-two -R 'installed_upgrade_real_kicad|installed_versions_upgrade_real'
```
