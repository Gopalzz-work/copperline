# Package a design for a person and for the next phase

`copperline generate handoff` copies each file of one design revision to a new directory. `copperline check handoff` examines such a directory later, also on another computer. Both commands work without KiCad and without a network.

**A package is a draft until a person signs it.** No command, option or file can replace the signature. A package is for the schematic only. It gives no permission to make a board, to order parts or to start production.

```sh
copperline generate bom <project> --output <new-directory>
copperline generate handoff <name.review.json> --output <new-directory> [--require approved]
copperline check handoff <directory> [--require approved]
```

[The example panel](../fixtures/panel/README.md) makes a complete package with one command.

## What a package has

The [review file](review.md) is the only manifest. It names the project, the requirements, each input and each result, and its digest covers all of them. The package has these files at the same relative places:

| Role | File | Necessary |
| --- | --- | --- |
| `sheet`, `settings`, `rules`, `toolchain` | `*.kicad_sch`, `*.kicad_pro`, `*.kicad_dru` and `copperline-toolchain.json` of the project | yes |
| `library`, `project` | The libraries and each other file of the project | no |
| `review`, `requirements` | The review file and the requirements | yes |
| `part` | The evidence records of the parts | yes |
| `schematic_check` | The report of `copperline check schematic` for this design | yes |
| `bom`, `test_points` | The parts list and the test points | yes |
| `drawings` | The [review drawings](review-drawings.md) with their `index.html` | yes |
| `assumptions`, `bench_procedure` | What nobody proved, and the proposed measurements for a later board | yes |
| `simulation` | The reports and inputs of the simulations | yes |
| `check`, `constraints`, `model`, `profile`, `file`, `evidence` | Each other input and each evidence file | no |

A file has the role of the first input that names it. So one file cannot be, for example, the assumptions and the simulation.

A person can open the package on another system. So a name that Windows cannot have is refused (`name_not_portable`): `<`, `>`, `:`, `"`, `|`, `?`, `*` or `\` in a name, a name of a device such as `aux.json`, a dot or a space at the end, and two names that differ only in the capital letters `A` to `Z`.

Copperline adds four files. The review cannot name a file with such a name (`reserved_name`).

| File | Content |
| --- | --- |
| `HANDOFF.html` | The page to open first: the state, the open decisions, what blocks, what waits for a board, and each file |
| `requirements-matrix.csv` | One line for each requirement, case and method, with the limits, the measured value and the state |
| `handoff.json` | The list of each file with its role, size and SHA-256 (`copperline.handoff.v1`), the manifest and the mark |
| `DRAFT-NOT-APPROVED.txt` | Only in a draft |

The drawings always say "DRAFT, NOT APPROVED", because a drawing cannot know the decision. The mark of the package is in `HANDOFF.html` and `handoff.json`.

## When a package is complete

`complete` is `true` only if all of this is true:

- Each necessary role has a file.
- No mandatory requirement with a check for the schematic stage is open or failed, except with a valid waiver.
- The check of the schematic passed, and also each other report with the kind `check` or `constraints`. No requirement must name them, and nobody can waive them.
- The check of the schematic, the parts list, the drawings and the test points are from this exact design and this KiCad version (`made_from` in [the review file](review.md#review-file)). Copperline compares only the sources that the review file states, so state each file that a report was made from, also its model and its limits.
- Each report of a simulation of Copperline that is a `.json` file of an input, or of the project, has a result. A report can have a value and no result, for example if the limit is inside the uncertainty of the value. A simulation with a failed result is complete: its row blocks, and a waiver for the row is possible. A variation study must pass. State the directory of each simulation, because Copperline does not examine a report that only a result names. It also does not examine a report whose name does not end with `.json`. It cannot examine the files of another program: a person must do that.
- The review drawings are complete and have no error. Correct an error of a drawing or of a fact, and make the drawings again. Nobody can waive it.
- The history of the decisions has no damage.

`generate handoff` also writes an incomplete package, so a person can see what is missing. It then exits with 3 (`incomplete_handoff`), the reports have `complete: false`, and `missing` and `blocking` have the reasons. With `--require approved`, it writes nothing without a valid approval of this exact manifest.

A missing input, for example a simulation model that was deleted, gives `missing_input` and no package.

## Interrupted copy

Copperline writes to `<name>.copperline-stage`, reads each copy again, and gives the directory its name in one step. An interruption never leaves a package with the final name. The next run stops with `staging_exists`. Look at the directory that is left, remove it, and run the command again.

## Examine a package

`check handoff` calculates everything again: the digest of each file, the files that the review names, the state of each requirement, and the signatures. It also makes `HANDOFF.html`, `requirements-matrix.csv`, the text of the draft and `handoff.json` again and compares the bytes. So a changed text is found, also if somebody wrote its new digest in the list.

| `problems[].reason` | Meaning |
| --- | --- |
| `file_missing`, `file_changed` | A file of the list is not there, or has other bytes |
| `file_not_listed`, `file_not_in_review` | The list and the review do not name the same files |
| `unknown_file`, `unreadable_directory` | The package has a file that nobody listed |
| `manifest_changed`, `list_differs` | The list is from another revision, or it says something else than the review |
| `content_differs` | A file that Copperline wrote does not say what the review says. This is examined only if there is no other problem. |
| `other_version` | Another version of Copperline wrote the package, so its texts cannot be compared. Use that version, or write a new package. |
| `history_damaged` | A decision is missing, or it changed |
| `approval_not_valid` | The mark says "approved", but no valid signature covers this manifest |
| `review_not_valid` | The review file cannot be read. Unknown files are then not searched. |

| Exit | Meaning |
| --- | --- |
| 0 | Complete and unchanged. The mark can be a draft. |
| 1 | Internal error, or the output cannot be written |
| 2 | Invalid input, for example `invalid_destination`, `destination_exists`, `staging_exists`, `missing_package`, `missing_input`, `reserved_name` or `name_not_portable` |
| 3 | `incomplete_handoff`, `not_approved`, `handoff_not_valid`, `missing_list`, `invalid_list` or `history_damaged` |

The page and the list of a draft show each decision as `open`, because the approvers are not the same on each computer. `copperline review` shows the decisions. After a waiver, write a new package, because a waiver changes the matrix.

A signature in the package adds a file to `<name>.decisions/`, and nothing else changes. The check permits these files, because the history protects itself. After the signature the package still has the mark of a draft. Write the approved package with `generate handoff <package>/<name>.review.json --output <new-directory> --require approved`.

## Parts list and test points

`generate bom` uses the netlist that KiCad exports from a private copy of the project.

- `bom.csv` has one line for parts with the same value, footprint, `Manufacturer`, `MPN` and fitted state: `References,Quantity,Value,Footprint,Manufacturer,MPN,Fitted`. A part that KiCad excludes from the parts list is not in it. `unidentified_lines` in the report counts the fitted lines without a manufacturer or a part number.
- `test-points.csv` has each part with a reference of `TP` and a number: `Reference,Net,Label,Sheet,Fitted`.
- A cell that a table program could run as a formula, for example `=1+2`, gets an apostrophe in front. A name such as `+3V3` stays as it is.

## Review a package

[The release review](release-review.md) has the steps for the example on Windows. In general:

1. Open `HANDOFF.html`. It must say what blocks: nothing.
2. Open `drawings/index.html` and follow each signal. Write each place that is not clear.
3. Copy the project directory to another place and open that copy in KiCad. KiCad writes local files, and the package must stay as it is.
4. To change something, change the copy, save it, and make a new package from it. The package before the change stays as it is, and each decision for it is not valid for the new one.
5. Read the assumptions and the risks of each item.
6. Approve and sign the exact manifest as in [Authority](review.md#authority).

## Limits

- 1024 files, 16 MiB for each file, and the [limits of the review](review.md). A review can have a board of up to 128 MiB, but a package cannot: more than 16 MiB gives `limit_exceeded`, and nothing is written.
- The reports of KiCad and of the simulators can have the paths of temporary files. On Windows, such a path can have the name of the user. Read the files in `evidence/` before you give a package to other persons.
- The package has the evidence, and not the programs. To repeat a simulation, install the versions in the reports.
- The installed libraries of KiCad are not in the package. The toolchain record has their fingerprints, and each sheet has a copy of its symbols.
- `check handoff` proves that the files are those of the manifest. It does not prove that the circuit works. A person who can sign can also sign a bad design.
- Names are compared without the capital letters `A` to `Z` only. Two names that differ in another capital letter, for example `Ä`, are not found.

## Tests

| Test | Property |
| --- | --- |
| `unit_handoff` | Each problem and each missing role, a proved and a forged approval, an approval of an earlier revision, the readers and writers of the lists |
| `installed_handoff` | The installed commands without KiCad: parts list, each blocked package, an interrupted copy, arguments. No agent can sign. |
| `real_handoff_complete` | `fixtures/panel` with the real KiCad, ngspice and OpenModelica: brief to package, replay at another place without these programs, the same reports through MCP, one edit with its undo, an interrupted copy |
| `real_handoff_blocked` | The same with an old stock response, a failed start of the supply and a missing model |
| `real_handoff_edited` | A person changed a value and a net class that no requirement names. The package is not complete. |
| `real_handoff_upgrade` | K1 to K4 on `fixtures/panel`, and a package of the upgraded project without a decision |
| `fuzz_replay` | The reader of `handoff.json` (`handoff-json`) |

The four real tests need `-DCOPPERLINE_HANDOFF_TESTS=ON`. The last one also needs `-DCOPPERLINE_KICAD_EARLIER_CLI=<kicad-cli 10.0.8>`. `.github/checks/engine-handoff.sh` runs them without a network.
