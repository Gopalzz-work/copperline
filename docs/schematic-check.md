# Schematic check and upgrade check

`copperline check schematic` compares what KiCad reads from a project with a reviewed expectation. `copperline check upgrade` compares a project with its copy after a KiCad upgrade. Both run the selected, verified `kicad-cli` on private copies. They do not change the project.

**A pass is not an approval.** It says that the parts, the connections and the findings of KiCad are as expected. It does not say that the circuit works.

```sh
copperline generate expectation <plan.json> --output <new-file> [--findings-from <project>]
copperline generate expectation --project <project> --output <new-file>
copperline check schematic <project> --expect <expectation.json>
copperline check upgrade <project> [--target <upgraded-project>] [--evidence <expectation.json>]
```

The commands use the toolchain discovery and the machine settings of [the inspection CLI](inspect-cli.md). An agent can use `check schematic` through [MCP](mcp-server.md) as `check_schematic`.

| Exit | Meaning |
| ---: | --- |
| 0 | `pass` or `no_design_change`: each item in scope was compared, and there is no difference that blocks or needs a review. |
| 1 | Internal error or output error. |
| 2 | Invalid input, for example an expectation with another digest. |
| 3 | A complete check that failed or needs a review, or a check that is not complete. |
| 4 | An unsupported scope, for example an older format without a conversion. |
| 5, 6, 7 | Failure of `kicad-cli`, timeout, or missing or unsupported installation. |

An exit of 0 from `kicad-cli` alone never gives a pass.

## Upgrade a project

1. Run `copperline check upgrade <project>`. Copperline makes the upgraded copy itself. If the project has an older format, it converts the copy.
2. Read `summary` and `adoption.state`.
3. If the state is `ready_for_confirmation`, a person can confirm the upgrade. If not, `differences.items` has the reasons.

| `verdict` | `adoption.state` | Exit | Meaning |
| --- | --- | ---: | --- |
| `no_design_change` | `ready_for_confirmation` | 0 | No electrical, field or placement change. |
| `review_required` | `needs_review` | 3 | No electrical change, but a person must look at the list, for example at a changed drawing. |
| `design_changed` | `blocked` | 3 | The upgrade changes the design. |
| `inspection_only` | `blocked` | 3 | There is no accepted result of the KiCad that wrote the source. The comparison is information only. |
| `incomplete` | `blocked` | 3 to 7 | A part of the comparison has no result. |

This command only compares. To upgrade a project, use [`copperline upgrade`](upgrade.md). It makes the evidence and the copy, runs this comparison, and adopts the result after a confirmation.

### Which source results are accepted

The upgrade needs a correct result for the source. `adoption.source_basis` names it.

| `source_basis` | Condition |
| --- | --- |
| `stored_evidence` | `--evidence` is an expectation of this project. It has the same hash for each input file, the KiCad build of `copperline-toolchain.json`, and the same library fingerprints. |
| `recorded_toolchain` | No evidence was given. The selected KiCad is the recorded one and the libraries are the same. |
| `current_formats` | No evidence was given and the project has no record, but each file already has the format of the selected KiCad. |
| `none` | None of these. The verdict is `inspection_only`. |

Evidence that does not agree is never ignored: `evidence_problem` gives `not_a_project_baseline`, `other_inputs`, `no_recorded_toolchain`, `other_toolchain` or `other_libraries`, and the basis is `none`. An older source without evidence gives `no_evidence`.

**Limit:** Copperline supports KiCad 10 only, so it cannot make evidence with KiCad 9. A project in a KiCad 9 format is always `inspection_only`. [`copperline upgrade`](upgrade.md) makes the evidence if the old build is still installed. If the new build replaces it, make the evidence before that:

```sh
copperline generate expectation --project <project> --output <project>-evidence.json
```

## Expectation

An expectation is one JSON file with the schema `copperline.expectation.v1`. It says what KiCad must read from the project. There are two sources.

| Source | Content |
| --- | --- |
| A [schematic plan](schematic-generation.md#input) | Parts, fields `Manufacturer` and `MPN`, fitted states, sheets and nets from the plan, the circuit and the part records. No generated project is read. It has no accepted finding. |
| An accepted project (`--project`) | What the selected KiCad reads now: also all fields, the findings, the drawings and the hashes of the input files. **It repeats each error of that project.** Use it only for a project that a person accepted. |

`--findings-from <project>` adds the findings of an accepted project to the expectation of a plan. Its digest is then in the list of inputs.

- The file has one line for each sheet, part and pin, so a version control system shows each change.
- `digest` is the FNV-1a hash of `content`. A changed file gives `expectation_changed`. The digest finds accidents. It is not a signature, and it does not show who reviewed the file.
- A command never replaces an expectation, and a check never writes one. After an intended change of the design, make a new file and compare the two.
- Keep the file outside the project directory. In it, it is one more input file of the project.

## What the check compares

`checks` has one entry for each row, with `result`, `compared` and `differences`. `complete` is `true` only if each of them, without `board_parity`, has a result, and at least one part and one pin were compared.

| `id` | Comparison |
| --- | --- |
| `hierarchy` | Each sheet by its path of UUIDs, with its file |
| `components` | Each part by the paths of its symbols: units, value, footprint, library symbol |
| `fields` | The other fields |
| `fitted` | Do not populate, in the bill of materials, on the board |
| `connectivity` | Each net as a set of physical pins |
| `electrical_rules` | Each finding of KiCad by identity |
| `drawings` | One SVG file for each sheet |
| `identifiers` | Each UUID is valid and unique, and stays after a save |
| `placement` | Position, rotation and text of symbols, labels, sheet pins, marks and lines, before and after a save |
| `files` | Upgrade only: each file, and if only its format changed |
| `resave` | The project after `sch upgrade --force`: connections, identifiers and placement |
| `board_parity` | `not_applicable` without a board. With a board, `not_checked`: Copperline does not compare the board with the schematic yet. |

`not_checked` lists what the check does not cover.

### Nets

The identity of a pin is the path of its symbol and its physical number. A reference is only a name. Thus a new annotation is not a rewiring, and a label on a wrong net is found also if KiCad reports nothing.

| `kind` | Meaning | Design | Upgrade |
| --- | --- | --- | --- |
| `net_split`, `net_joined` | One net became more nets, or more nets became one | blocks | blocks |
| `pin_moved` | A pin is on another net | blocks | blocks |
| `pin_missing`, `pin_extra` | A pin is only on one side | blocks | blocks |
| `no_connect_changed` | A no-connect mark | blocks | blocks |
| `net_name_moved` | A name of one net is now on another net | blocks | blocks |
| `net_renamed`, `reference_changed`, `sheet_renamed` | Only a name | note | blocks |

Each other difference of a part, field, fitted state, sheet or file blocks. In an upgrade, a changed drawing, a removed finding and a rule that became active need a review. `file_format_only` is a note: the file has another format and the same content.

### Findings of KiCad

`findings` sorts each finding into `new`, `fixed`, `unchanged` or `excluded`. The identity is the rule, the severity, the sheet path and the items with their UUIDs and positions. It is never the number of findings or the text, because KiCad translates the text. A new finding blocks, also if another one disappeared. A new exclusion and a new ignored rule also block.

KiCad runs with `LC_ALL=C` and a private configuration in English.

## Failures of a tool

Each call has a time limit and a limit for its captured output. Linux and Windows also have a limit for its memory, and Linux for the size of each file. macOS has neither.

| `error.reason` | Cause |
| --- | --- |
| `kicad_timeout` | The time limit of `COPPERLINE_KICAD_TIMEOUT_MS` ended |
| `kicad_start_failed` | The program did not start |
| `kicad_exit`, `kicad_signal` | Another exit status, or a signal |
| `kicad_output_limit` | Too much output |
| `kicad_no_output` | The program ended without its file, or the file is empty |
| `erc_malformed`, `netlist_malformed`, `drawing_malformed` | A cut or damaged file |
| `erc_partial`, `netlist_partial` | A part of the report is absent, for example a severity |
| `erc_other_source`, `netlist_other_source` | A report of another file |
| `erc_other_release`, `netlist_other_release`, `erc_schema` | A report of another KiCad or another report format |
| `erc_sheets_differ`, `netlist_sheets_differ`, `netlist_parts_differ` | The report does not have the sheets or parts of the files |
| `drawings_partial` | Not one drawing for each sheet |
| `toolchain_changed` | The installation changed during the check |
| `nothing_to_compare` | The project has no part or pin of the expectation |

Each of these gives `complete: false` and the verdict `incomplete`.

## Notes about KiCad 10.0.8

- KiCad exits with 0 if a sheet file is missing. Copperline refuses the project.
- KiCad gives a random UUID to each object without one, at each read. Then a finding can name another pin of the same part. The report has the note `identifier_added`. Save the project with KiCad one time to give each object a UUID.
- KiCad makes one net for the pads of one graphic pin. It gives each pin of the type `no_connect` its own net, also for pins at one point.
- KiCad ignores four rules by default: `footprint_filter`, `four_way_junction`, `simulation_model_issue` and `single_global_label`. The expectation of a plan lists them.
- There is no limit for the number of findings of one rule. A test had 4,000.
- The check uses only the library tables of the installation and the project. KiCad reports a part of a library in the tables of the user as `lib_symbol_issues`.

## Limits

| Item | Limit |
| --- | ---: |
| Sheets, parts | 256 and 2,048 |
| Pins, nets | 65,536 each |
| Fields | 32,768 |
| Findings, and items in them | 8,192 and 16,384 |
| Differences in the report | 512. `count` is the full number, and `omitted` says how many are not in the list. |
| Memory of KiCad (Linux and Windows), one file that it writes (Linux) | 4,095 MiB and 256 MiB |
| Length of the name of a drawing | 127 bytes. KiCad makes it from the names of the sheets. A longer name stops the check. |

## Tests

| Test | Evidence |
| --- | --- |
| `unit_kicad_readers` | The readers of the netlist and the rules report, with a change of each part of a report |
| `unit_snapshot_compare` | Each kind of difference, and a new annotation without one |
| `unit_expectation` | The file, its digest and its limits |
| `unit_schematic_random` | The expectation of random designs has the nets of the circuit, in each order of the input |
| `installed_schematic_check` | The command with recorded answers: each failure of a tool, each kind of incomplete result, a German report |
| `installed_upgrade_check` | The verdicts of an upgrade and the rules for evidence |
| `installed_schematic_real_check` | KiCad 10.0.8: labels on wrong nets that KiCad accepts, a new annotation, parts that are not fitted, an absent sheet, a project of ten sheets and an upgrade from KiCad 9 |
| `installed_schematic_real_kicad`, `_local`, `_numbers` | KiCad 10.0.8 reads from a generated project what the plan says |
| `fuzz_replay` | The four new readers |
