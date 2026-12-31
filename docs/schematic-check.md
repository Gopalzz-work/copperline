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
2. Read `summary` and `adoption.state`. If the verdict is `inspection_only`, both `summary` and `adoption.next_step` have the one command to do next.
3. If the state is `ready_for_confirmation`, a person can confirm the upgrade. If not, `differences.items` has the reasons.

| `verdict` | `adoption.state` | Exit | Meaning |
| --- | --- | ---: | --- |
| `no_design_change` | `ready_for_confirmation` | 0 | No electrical, field or placement change. |
| `review_required` | `needs_review` | 3 | No electrical change, but a person must look at the list, for example at a changed drawing. |
| `design_changed` | `blocked` | 3 | The upgrade changes the design. |
| `inspection_only` | `blocked` | 3 | There is no accepted result of the KiCad that wrote the source. The comparison is information only. |
| `incomplete` | `blocked` | 3 to 7 | A part of the comparison has no result. |

This command only compares. To upgrade a project, use [`copperline upgrade`](upgrade.md). It makes the evidence and the copy, runs this comparison, and adopts the result after a confirmation.

**KiCad saves the private copy of the target one time before the comparison.** `resave_differences` compares the files that you gave with the files after that save. It has these items only:

- The UUIDs of the files.
- The symbols, labels, directive labels, child sheets and their pins, junctions, no-connect marks, bus entries, wires, buses, texts and rule areas: text, position, fields and the five statements `dnp`, `in_bom`, `on_board`, `exclude_from_sim` and `in_pos_files`. For a wire, a bus and a rule area, the position is the first two points.

It does not have a change of another object, for example an image, a text box, a table, a graphic line, a group or a definition in `lib_symbols`. It also does not have the font or the color of an object. The netlist, the rules report and the drawings are those after the save.

### Which source results are accepted

The upgrade needs a correct result for the source. `adoption.source_basis` names it.

| `source_basis` | Condition |
| --- | --- |
| `stored_evidence` | `--evidence` is an expectation of this project. It has the same hash for each input file, the KiCad build of `copperline-toolchain.json`, and the same library fingerprints. |
| `recorded_toolchain` | No evidence was given. The selected KiCad is the recorded one and the libraries are the same. |
| `none` | None of these. The verdict is `inspection_only`. |

If the basis is `none`, `evidence_problem` has the cause and `next_step` has the command. Evidence that does not agree is never ignored.

| `evidence_problem` | Cause | Next step |
| --- | --- | --- |
| `no_recorded_toolchain` | The project does not record its KiCad. Files with current formats do not say which build and which libraries wrote them. | `copperline roundtrip <project> --copy <new-directory> --toolchain-only`, then check that copy |
| `no_evidence`, older format | Copperline cannot run the KiCad that wrote the source. | `copperline roundtrip <project> --copy <new-directory> --convert`, then a person compares the two projects |
| `no_evidence`, another recorded KiCad 10 | There is no result of the recorded KiCad. | `copperline generate expectation --project <project> --output <file>` with the recorded KiCad, then `--evidence <file>` |
| `not_a_project_baseline`, `other_inputs`, `other_toolchain`, `other_libraries` | The file is not evidence for these files, this KiCad or these libraries. | The same command |

**Limit:** Copperline supports KiCad 10 and later, so it cannot make evidence with an older KiCad. A project in an older format is always `inspection_only`. [`copperline upgrade`](upgrade.md) makes the evidence itself if the old build is still installed. If the new build replaces it, make the evidence before that:

```sh
copperline generate expectation --project <project> --output <project>-evidence.json
```

## Expectation

An expectation is one JSON file with the schema `copperline.expectation.v1`. It says what KiCad must read from the project. There are two sources.

| Source | Content |
| --- | --- |
| A [schematic plan](schematic-generation.md#input) | Parts, fields `Manufacturer` and `MPN`, fitted states, sheets and nets from the plan, the circuit and the part records. No generated project is read. It has no accepted finding. |
| An accepted project (`--project`) | What the selected KiCad reads now: also all fields, the findings, the settings of the rules check, the drawings and the hashes of the input files. **It repeats each error of that project.** Use it only for a project that a person accepted. |

`--findings-from <project>` adds the findings of an accepted project to the expectation of a plan. Its digest is then in the list of inputs.

- The file has one line for each sheet, part and pin, so a version control system shows each change.
- `digest` is the FNV-1a hash of `content`. A changed file gives `expectation_changed`. The digest finds accidents. It is not a signature, and it does not show who reviewed the file.
- A command never replaces an expectation, and a check never writes one. After an intended change of the design, make a new file and compare the two.
- **Generate an expectation again if it is from a version without the correction of [issue #162](https://github.com/Gopalzz-work/copperline/issues/162) and has a finding.** Such a file has only the objects that KiCad named, and this version also has [the inputs of the rule](#the-inputs-of-a-rule). So the check shows each of these findings as `new` and `fixed`, although the design did not change. This applies also to a file for `--evidence`. Compare the old and the new file before you accept the new one.
- **Generate an expectation again if it is from a version without the correction of [issue #158](https://github.com/Gopalzz-work/copperline/issues/158).** Such a file has the pin and the second name that KiCad took at random. This version identifies the same findings by the symbol and has one finding for each name. So the check shows them as `new` and `fixed`, although the design did not change. This applies to a project with a symbol off the grid or a net with more than two names, and also to a file for `--evidence`. Compare the old and the new file before you accept the new one.
- Keep the file outside the project directory. In it, it is one more input file of the project.

## What the check compares

`checks` has one entry for each row, with `result`, `compared` and `differences`. `complete` is `true` only if each of them, without `board_parity`, has a result, and at least one part and one pin were compared.

| `id` | Comparison |
| --- | --- |
| `hierarchy` | Each sheet by its path of UUIDs, with its file |
| `components` | Each part by the paths of its symbols: units, value, footprint, library symbol |
| `fields` | The other fields. An upgrade also compares the fields of each symbol, label and sheet in the files |
| `fitted` | Do not populate, in the bill of materials, on the board. Each unit of a part must have the same [effective state](#parts-with-more-units). An upgrade also compares each symbol in the files, with `exclude_from_sim` and `in_pos_files` |
| `connectivity` | Each net as a set of physical pins |
| `electrical_rules` | Each finding of KiCad by identity, and each setting of the rules check |
| `drawings` | One SVG file for each sheet |
| `identifiers` | Each UUID is valid and unique, and stays after a save |
| `placement` | Position, rotation and text of symbols, labels, sheet pins, marks and lines, before and after a save |
| `files` | Upgrade only: each file, and if only its format changed. That is true only if the selected KiCad writes the same bytes from the source and from the target |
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

KiCad makes the name of a net without a label from one of its pins, for example `Net-(R1-Pad1)`. The comparison ignores such a name only if the net has that pin. A label with the same form is a name of the design.

### Parts with more units

The netlist of KiCad has the statements of one unit only, and it joins the fields of all units. Thus these differences come from the files:

| `kind` | Meaning | Design | Upgrade |
| --- | --- | --- | --- |
| `unit_attributes_differ` | Units of one part have other effective states for do not populate, in the bill of materials or on the board | blocks | not used |
| `object_field_changed` | A field of one symbol, label or sheet | blocks after a save | blocks |
| `object_attribute_changed` | A statement of one symbol, sheet or area, for example do not populate | blocks after a save | blocks |

The effective state of a unit in KiCad has three sources: the symbol, each sheet symbol above it, and each rule area around the symbol. One source is sufficient, for example for do not populate. A rule area around a sheet symbol has no effect on the parts in that sheet. The check uses the symbol and the sheets, for each use of a sheet file.

**A rule area can stop the check.** KiCad finds with the drawn body of a symbol if it is in an area, and Copperline does not have that shape. If an area sets one of the three statements, and its sheet has a unit of a part with more units that does not have that state already, the check is not complete. The reason is `rule_area_units`. Set the attributes on the symbols and not on the area.

Each other difference of a part, field, fitted state, sheet or file blocks. In an upgrade, a changed drawing, a removed finding and a rule that became active need a review. `file_format_only` is a note: the file has another format and the same content. `file_not_confirmed` needs a review: KiCad gave a random UUID to an object without one, so two saves of the source are not equal.

### Findings of KiCad

`findings` sorts each finding into `new`, `fixed`, `unchanged` or `excluded`. The identity is the rule, the severity, the sheet path and the items with their UUIDs and positions. It is never the number of findings or the text of KiCad, because KiCad translates it. [Each input that KiCad reads for the rule](#the-inputs-of-a-rule) is also a part of the identity. A new finding blocks, also if another one disappeared. A new exclusion and a new ignored rule also block.

KiCad takes some items of a finding at random. Copperline makes these findings depend on the files only. For most rules of the connections, it [lists all objects of the net](#the-list-of-a-net). Three other cases are:

- **`endpoint_off_grid`:** KiCad reports a symbol that is off the grid at the first pin in its list. If the file does not have the pins of a symbol with their UUIDs, KiCad adds them in a random order. For the rules check only, Copperline adds these pins to its private copy in a fixed order, each with a fixed UUID. The identity of the finding is then the UUID and the position of the symbol, and its text names only the symbol, for example "Symbol U1". The report does not name the pin: open the sheet in KiCad to see which pins of the symbol are off the grid. Each unit of a part is a symbol of its own, so another unit off the grid is a new finding. The text of a pin number has no limit here, for example `EXPOSED_THERMAL_PAD` or `[1-300]`.
- **Two pins with one number:** KiCad gives them to the UUIDs of the file at random. So a symbol with such pins is off the grid by its own UUID and position too. In each other finding, the position identifies such a pin, and its UUID does not count. If the symbol has no UUID, only its position counts.
- **`multiple_net_names`:** KiCad reports a net at its first name and one other name, and it takes the other name at random. If the net has more than two names, or a name at two places, Copperline reads the names of the net from the sheet file. The names are those of labels, ports and power symbols. A hidden power input of another part also gives its name to the net, because KiCad connects it to a global net. The report then has one finding for each other name. Thus another name on the net is a new finding. If a name of the net [is not sure](#inputs-that-are-not-sure), each edit of the project needs a review.

  **The check stops if a sheet has such a finding and Copperline cannot read the names,** because the second name would stay random. The message names the sheet. The reason is `limit_exceeded` for a sheet with more than one of these numbers:

  - 16,384 objects that connect: symbols, sheets and their pins, wires, buses, bus entries, junctions, no-connect marks, labels and directives
  - 16,384 instances of its symbols and child sheets. A symbol on a sheet file that the project uses three times has three instances
  - 32,768 pins of symbols
  - 2,048 symbol definitions, 65,536 pins in them, 16,384 pins with an alternate function, or 8 MiB of names

  The reason is also `limit_exceeded` or `malformed_sheet` for an object or a definition of a symbol that cannot be read. A long pin number is not an error. Texts and drawings do not count.

  If a sheet with too many objects, instances or pins has exactly two names, the check does not stop, because KiCad has no choice. Each label, port, pin of a power symbol and hidden power input counts as one name. Move a part of the sheet to a child sheet, or remove the second name of the net.

If Copperline cannot read the pins of a symbol definition in a sheet, the check stops with `malformed_sheet`, because these findings would stay random. An example is a unit whose name does not end with the numbers of the unit and the body style. KiCad 10 reads such a sheet as empty and gives no error, so the check can also stop before that with `netlist_parts_differ`. More than 65,536 such pins give `limit_exceeded`.

#### The inputs of a rule

KiCad names one or two objects of a finding. For most rules it does not say which object, unit, text or variable has the fault, and for some rules it takes the object at random. So the report can be equal although there is one more fault. **A finding is `unchanged` only if each input that KiCad reads for its rule and its objects is the same.** Copperline reads the inputs from the files of the project and gives the finding one hash of them, which is `inputs` in the expectation.

If an input changed, the finding is `new` and `fixed`. The state of `eval` is then `needs_review`, and `check schematic` fails. **A harmless change of an input needs a review too,** for example a new correct pin on a net with a finding. This is intentional, because the report of KiCad cannot show which change is harmless. A change of another part, net or sheet keeps the finding `unchanged`, and so does a new annotation.

| Input | Content |
| --- | --- |
| nets of the objects | Each object of the net on all sheets: its kind, its UUID, its sheet and its name, and the number, the function and the type of a pin. What touches each object, and at which end of a wire. A bus is one net with each net that has an entry to it, or that has the name of a member on the same sheet. There is no position, so a net can move as a whole |
| nets of all pins of the part | The same for each pin of all placed units with this reference |
| placed units | The numbers of the units of the part on all sheets |
| units and pins of the definition | All units of the symbol definition in the sheet, also those that are not placed, with the number, the name and the type of each pin |
| ends off the grid | For each end of a line or pin of a symbol: if it is on the grid, and the type of the pin |
| names | The text of a label, the value of a power symbol, or the name of a child sheet |
| field names | The name of each field of the object |
| footprint, net class field, library identifier | This field or statement of the object |
| texts of the object | All fields and texts of the object. Not its reference, if no text has a variable |
| complete definition | The symbol definition in the sheet with its graphics, fields and texts. The order of its parts, an empty field and a setting with the usual value do not count, because KiCad changes them when it saves the sheet |
| footprint filters | The field `ki_fp_filters` of the symbol definition in the sheet |
| texts of the definition | The texts and text boxes that the symbol definition draws, with the values of their text variables |
| net classes | The names of the net classes in the project file |
| libraries | The library table of the project for symbols or for footprints, and the files of the library that the symbol or its footprint names, if it is in the project. Also the version of KiCad and the [fingerprint of its libraries](#rules-with-an-installed-library) |
| text of the finding | The words that KiCad writes |
| all files | [No input is known](#inputs-that-are-not-sure), so this has each file of the project that KiCad can read |

**A text with a variable has more inputs,** because KiCad looks for `${NAME}` in the fields of the object, in the child sheets and title blocks, and in the project file. The hash then has all texts and the reference of the object, all texts of the child sheets and title blocks, and for each name its value in the project file or the fact that the project file does not have it.

The severity of a rule, the map of the pin conflicts, the grid and the bus aliases are inputs of the rules too. They are [settings of the project](#settings-of-the-rules-check), and a change of one of them is a difference of its own.

This table has each rule of KiCad 10.0.9, from its files `erc.cpp` and `connection_graph.cpp`. The test `unit_rule_inputs` compares it with the program, and it changes each input of each rule. The rules that must then have a new finding are in the test, from the source of KiCad. A rule that is not in the table, for example of a later version, has the inputs "all files".

| Class | Rules |
| --- | ---: |
| Complete inputs | 40 |
| Complete inputs, except the installed libraries | 3 |
| All files, because Copperline does not know each input | 1 |
| `kicad-cli` does not report the rule | 6 |

| Rule | What KiCad shows | Inputs |
| --- | --- | --- |
| `bus_to_net_conflict` | One wire or label, and one bus or label, for a net. [With a list](#the-list-of-a-net) | nets of the objects |
| `bus_to_bus_conflict` | One label and one port, at random. With a list. [Exception](#faults-that-kicad-does-not-report) | nets of the objects |
| `net_not_bus_member` | One bus entry, at random, and its bus. With a list. [Exception](#faults-that-kicad-does-not-report) | nets of the objects |
| `no_connect_connected` | One pin and one no-connect mark, at random. Or a pin with the type for no connection and one object at it. With a list. [Exception](#faults-that-kicad-does-not-report) | nets of the objects |
| `no_connect_dangling` | One mark. With a list | nets of the objects |
| `label_dangling` | The first free label of a net on one sheet. With a list | nets of the objects |
| `wire_dangling` | At most four wires. With a list | nets of the objects |
| `pin_not_connected` | One pin of a net, a sheet pin, or a port. With a list for a pin of a symbol | nets of the objects |
| `pin_to_pin` | Two pins of a net. With a list | nets of the objects |
| `pin_not_driven`, `power_pin_not_driven` | One pin of a net. With a list | nets of the objects |
| `multiple_net_names` | The first name and one other name, at random. [One finding for each name](#findings-of-kicad) | nets of the objects |
| `isolated_pin_label` | A label. It does not show the pin | nets of the objects |
| `unconnected_wire_endpoint` | The wire, and not which end is open | nets of the objects |
| `hier_label_mismatch` | One sheet pin or port for each name | nets of the objects |
| `label_multiple_wires` | The first label at a place and three wires | nets of the objects |
| `four_way_junction` | Four of the wires and pins at a place | nets of the objects |
| `same_local_global_label`, `same_local_global_power` | One global and one local object for each text. The nets are those of all objects with this text. If a label with the text has no UUID, the finding has the first label of each kind | nets of the objects |
| `duplicate_pins` | The first conflict of a pin number. A part in the netlist stops the check before, with the reason `pin_on_two_nets` | nets of all pins of the part, placed units, units and pins of the definition |
| `different_unit_net` | Two units | nets of all pins of the part, placed units, units and pins of the definition |
| `ground_pin_not_ground` | Each pin of a part with a ground name on another net | nets of all pins of the part, placed units, units and pins of the definition |
| `missing_unit`, `missing_input_pin`, `missing_bidi_pin`, `missing_power_pin` | At most three units | placed units, units and pins of the definition |
| `stacked_pin_name` | Each pin with a wrong number | placed units, units and pins of the definition |
| `endpoint_off_grid` | The first pin of a symbol, or one end of a wire | ends off the grid |
| `duplicate_sheet_names`, `similar_labels`, `similar_power`, `similar_label_and_power` | Each pair of objects | names |
| `single_global_label` | Each label | names |
| `field_name_whitespace` | The object and one field | field names |
| `different_unit_footprint` | Each unit with another footprint than the first one | footprint |
| `undefined_netclass` | Each object with the field | net class field, net classes |
| `footprint_filter` | Each symbol | footprint, footprint filters |
| `footprint_link_issues` | The first problem of each symbol | footprint, libraries |
| `lib_symbol_issues` | The first problem of each symbol | library identifier, libraries |
| `lib_symbol_mismatch` | Each symbol, and not which part of the definition is different | library identifier, complete definition, libraries |
| `unresolved_variable` | The object, and not the text or the variable | texts of the object, texts of the definition |
| `generic-warning`, `generic-error` | The words of `${ERC_WARNING}` or `${ERC_ERROR}` in a text of the schematic | texts of the object, texts of the definition, text of the finding |
| `simulation_model_issue` | Each symbol with the words of the simulator. The model files can be at each place | all files |
| `bus_definition_conflict`, `bus_entry_needed`, `extra_units`, `unannotated`, `duplicate_reference`, `unit_value_mismatch` | `kicad-cli` does not report them | all files |

##### Rules with an installed library

`lib_symbol_issues`, `lib_symbol_mismatch` and `footprint_link_issues` also read the libraries of the KiCad installation. The fingerprint of these libraries has only their table and one library. **So an existing finding of a symbol can stay `unchanged` if another installed library changes and the version of KiCad does not.** For example, somebody edits `Device.kicad_sym` in the installation. A new finding of another symbol is always `new`. If you change an installed library, examine the findings of these three rules in KiCad.

An expectation of an earlier version of Copperline has no `inputs`. Each finding of it is then `new` and `fixed`. [Generate the expectation again](#expectation).

#### Inputs that are not sure

Sometimes Copperline does not know an input, or only KiCad can read it. **The finding is then `unchanged` only if no file of the project that KiCad can read is different,** and KiCad and the fingerprint of its libraries are the same. These files do not count, because KiCad never reads them as a part of the design: `*.kicad_prl`, `fp-info-cache`, the lock files `~*.lck`, the backups `<project>-backups/*.zip`, and [the records of Copperline](#records-that-do-not-count). Its text starts with "Copperline cannot find a new fault here, because", and `inputs` has a word for the reason and the digest of the files. After each edit, examine the finding in KiCad.

| `inputs` | Reason |
| --- | --- |
| `text_variable` | A label on the sheet of the net has `${` or `@{` in its name. Only KiCad resolves the name of a net. The name of a global label, a port, a sheet pin or a power symbol can be on each net, so such a name applies to all sheets |
| `text_value` | A text of the object has a variable that Copperline cannot resolve: a field of another part such as `${U2:VALUE}`, a value of a net or a simulation, a variable in a variable, or an expression `@{...}`. Or the sheet does not have the definition of the symbol |
| `equal_uuids` | Two sheet files have the object with the same UUID, for example `ch1` and its copy `ch2`. KiCad reports most of these rules at the root sheet, so the report does not say which file has the fault. This applies to each rule. To correct it, give the objects of the copy new UUIDs |
| `bus_alias` | The net has a bus, and a sheet file has the bus aliases of a format before KiCad 10 |
| `other_library` | The library of the symbol or its footprint is at another place than `${KIPRJMOD}` or the libraries of KiCad, or its type is not `KiCad`, or its path has another variable or a part such as `..`. Or the table has a row of the type `Table`, more than 1,024 libraries, or a form that Copperline cannot read |
| `limit` | A sheet file is over [the numbers above](#findings-of-kicad), or it or the project file cannot be read |
| `not_followed` | The object of KiCad is not in the sheet files at its place, or it has no UUID and can be on a child sheet. Save the project with KiCad one time to give each object a UUID |
| `all_files` | The rule has the inputs "all files", or the finding has no object, for example a text of the drawing sheet |

##### Records that do not count

KiCad never reads these records of Copperline, so a new, changed or removed one changes no finding:

| File | Place |
| --- | --- |
| `copperline-schematic.json`, `copperline-pins.json`, `copperline-toolchain.json`, `copperline-upgrade.json`, `copperline-constraints.json`, `copperline-review/*.svg` | The directory of the project |
| [`<board>.obligations.jsonl` and `<board>.layout-profile.json`](layout-obligations.md#project-files) | Beside the board, in each directory |
| [`<board>.routes.json`](local-router.md#the-record) | Beside the board, in each directory |
| [`<board>.requests/<number>.json`](board-requests.md), and `<number>.new` of a stopped command | Beside the board, in each directory |
| [`<name>.review.json`](review.md), and `<number>.json`, `<number>.json.sig` and `<number>.new-<digit>` in `<name>.decisions/` | Each directory |
| `*.copperline-stage/copy` of a stopped copy of a board | Each directory |

Each other file counts, also a file with a name that you give, such as a picture of the board or an expectation. If it changes, examine the findings that are not sure again, or keep such files outside the project.

#### The list of a net

For the rules in this table, Copperline also replaces the objects of KiCad with **all** objects of the net that the rule examines. The list is for a person, and the inputs decide if the finding is the same one:

| Rule | Objects in the list | Where |
| --- | --- | --- |
| `bus_to_net_conflict` | Wires, buses, labels, ports and sheet pins | One sheet |
| `net_not_bus_member` | Bus entries, labels, ports and sheet pins | One sheet |
| `wire_dangling` | Wires and bus entries | One sheet |
| `pin_not_connected` | Pins | One sheet. A power symbol that touches nothing has a finding of its own |
| `bus_to_bus_conflict` | Labels, ports and sheet pins | One sheet |
| `no_connect_connected`, a net with a no-connect mark | Pins and no-connect marks | All sheets |
| `no_connect_connected`, a pin with the type for no connection | All objects at the pin | One place |
| `label_dangling` | Labels, ports and directives | One sheet |
| `no_connect_dangling` | No-connect marks | One sheet |
| `pin_to_pin` | Pins | All sheets |
| `pin_not_driven`, `power_pin_not_driven` | Input and power input pins | All sheets |

- **The list also has objects without a fault.** Nobody can say from the report of KiCad which of the objects has the fault. The text of the finding says this, for example "A label is not connected. The list has all 2 objects that the rule examines there, also those without a fault."
- If the lists of the new and the fixed finding are equal, a wire, a name or a contact of the net changed. Compare the net in the two projects.
- The list shows 8 objects. For a larger net, the last item has the number of the other objects and one hash of all of them.
- Names with one text on a sheet are one net here, also if no wire connects them.

#### Faults that KiCad does not report

**In these cases, a new fault can give `ready_for_confirmation`, because KiCad says nothing about it.** Copperline compares the answers of KiCad and does not have rules of its own:

- **`net_not_bus_member`, `bus_to_bus_conflict` and `no_connect_connected`:** KiCad examines only one bus entry, one name of each kind or one no-connect mark of the net, and it takes this object at random. If only some of them have a fault, KiCad can give no finding in one run and a finding in the next run with the same files. The state and the digest can then change. A finding of these rules that goes away gives `needs_review` in `eval`, because the fault can still be there.
- **A sheet file that the project uses two or more times:** KiCad examines a net of this file for one use only, if a label or a pin of the file gives the name. A fault that only another use has, for example at a port, gets no finding. The rules are `multiple_net_names`, `bus_to_net_conflict`, `bus_to_bus_conflict`, `net_not_bus_member`, `wire_dangling`, `unconnected_wire_endpoint`, `no_connect_connected`, `no_connect_dangling`, `pin_not_connected`, `label_dangling` and `isolated_pin_label`.

If the net already has a finding of the rule, a change of the net in each use gives `needs_review`. Examine a new bus, a new no-connect mark and a new use of a sheet in KiCad.

##### Labels without a UUID

For `same_local_global_label` and `same_local_global_power`, KiCad names the label with the lowest UUID, and it gives a label without a UUID a random one. Copperline then takes the first label of the sheets, so the finding is the same in each run. **It does not do this if a power symbol has the same name as the labels.** The finding can then name another label in each run, so the state and the digest can change with the same files. To correct it, save the project with KiCad one time, which gives each label a UUID.

The netlist, the names and classes of the nets, the settings and the hashes of the drawings were equal in each run of the same tests. The UUID in `identifier_added` is new in each run, because KiCad makes it.

#### Settings of the rules check

The project file has settings that can hide a finding, and the report of KiCad does not show them: the severities of the rules, the map of the pin conflicts, the connection grid and the bus aliases, as one hash. The order of the aliases and of their members has no effect. Copperline reads them from the project file. Each setting that is not the default of KiCad 10 is in the expectation, for example `rule_severities.pin_not_driven` or `pin_map.output.output`. A difference gives `rule_setting_changed`, and it blocks. The expectation of a plan has the defaults. A form that Copperline does not know gives `rule_settings_malformed`.

A finding that a person excluded in KiCad stays in the report as `excluded`, so it needs no such setting.

KiCad runs with `LC_ALL=C` and a private configuration in English. It also has a private directory for temporary files, so two checks can run at one time.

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
| `missing_cli`, `unreadable_libraries` | No tested KiCad is selected, or its library tables cannot be read |
| `toolchain_changed` | The source and the target select different KiCad installations. Set `KICAD_CLI` to the new KiCad. Copperline reads the installation one time, so it does not find a change of the installation during a check. |
| `nothing_to_compare` | The project has no part or pin of the expectation |

These errors are about the input or the computer:

| `error.reason` | Cause |
| --- | --- |
| `unreadable_expectation`, `invalid_expectation`, `expectation_changed` | The expectation cannot be read, has another form, or has another digest |
| `unreadable_project`, `unreadable_sheet`, `malformed_sheet` | A file of the project, or [the pins of a symbol definition](#findings-of-kicad) in it, cannot be read |
| `rule_settings_malformed` | A setting of the rules check that Copperline cannot compare |
| `duplicate_reference`, `unannotated_reference` | Two parts have one reference, or a part has none. Annotate the schematic in KiCad. |
| `rule_area_units` | The check cannot find [which units a rule area contains](#parts-with-more-units) |
| `unit_not_found` | The files do not have the symbol of a unit, or a sheet above it, with its UUID |
| `temporary_in_project` | `TMPDIR`, `TMP` or `TEMP` names a directory in the project. Copperline makes no directory there. |
| `invalid_destination` | That directory is in the libraries of an installed KiCad, for example through a link, or a library directory cannot be examined. If it is below the share directory of the selected KiCad, the reason is `probe_failed`. The own libraries of each installation count, also with `KICAD_SHARE`. Use a directory outside the KiCad libraries. |
| `pin_on_two_nets` | KiCad gives one pin on two nets |
| `limit_exceeded` | More than a [limit](#limits), or [the search for installations](inspect-cli.md#commands-that-need-the-complete-search) reached a limit |
| `destination_exists`, `write_failed` | The output file exists or cannot be written |
| `copy_failed`, `design_failed`, `check_failed` | A private copy, the design of a plan or the check stopped with an internal error |
| `cleanup_failed` | The private directory cannot be removed. The error names it. If the error has no directory, the directory is removed, but a handle did not close or the environment is not as before. On Windows, another program can have [a file of it open](roundtrip-cli.md#files-in-use-on-windows). |

Each of these gives `complete: false` and the verdict `incomplete`.

If SIGHUP, SIGINT, SIGQUIT or SIGTERM ends the command while KiCad runs, Copperline stops KiCad and removes its private directory. SIGKILL, a signal between two runs of KiCad, and the end of the process on Windows can leave a directory `copperline-check-*` in the directory for temporary files. It has a copy of the project. Remove it after you check who owns it.

## Notes about KiCad 10

These notes come from tests with KiCad 10.0.8. The tests below use 10.0.9.

- KiCad exits with 0 if a sheet file is missing. Copperline refuses the project.
- KiCad gives a random UUID to each object without one, at each read. The position then identifies the item of a finding, except for [a symbol off the grid](#findings-of-kicad). The report has the note `identifier_added`. Save the project with KiCad one time to give each object a UUID.
- The order of the findings in the report of KiCad is not the same in each run. An expectation has them in a fixed order. Its digest can change in two cases only: KiCad gives no finding for [a net of which it examines one object](#faults-that-kicad-does-not-report), or a finding of `same_local_global_label` or `same_local_global_power` has [labels without a UUID beside a power symbol of the same name](#labels-without-a-uuid).
- KiCad makes one net for the pads of one graphic pin. It gives each pin of the type `no_connect` its own net, also for pins at one point.
- KiCad ignores four rules by default: `footprint_filter`, `four_way_junction`, `simulation_model_issue` and `single_global_label`. The expectation of a plan lists them.
- There is no limit for the number of findings of one rule. A test had 4,000.
- The check uses only the library tables of the installation and the project. KiCad reports a part of a library in the tables of the user as `lib_symbol_issues`.

## Limits

| Item | Limit |
| --- | ---: |
| Sheets, parts | 256 and 2,048 |
| Pins, nets | 65,536 each |
| Fields | 32,768. In one sheet file: 262,144 |
| Settings of the rules check that are not defaults | 512 |
| Symbol definitions in one sheet file | 2,048 |
| Text variables of a project | 4,096 |
| Libraries in the tables of a project | 1,024 |
| Objects that connect, their instances, and pins, in a sheet with a finding of a net | [16,384, 16,384 and 32,768](#findings-of-kicad) |
| Findings, and items in them | 8,192 and 73,728 |
| Differences in the report | 512. `count` is the full number, and `omitted` says how many are not in the list. |
| Memory of KiCad (Linux and Windows), one file that it writes (Linux) | 4,095 MiB and 256 MiB |
| Length of the name of a drawing | 127 bytes. KiCad makes it from the names of the sheets. A longer name stops the check. |

## Tests

| Test | Evidence |
| --- | --- |
| `unit_kicad_readers` | The readers of the netlist and the rules report, with a change of each part of a report, and the settings of the rules check |
| `unit_snapshot_compare` | Each kind of difference, and a new annotation without one |
| `unit_sheet_rules` | Each choice that KiCad can make for the pins of a symbol, for the names of a net and for the order of the findings gives the same findings. Also a net with 4,000 names in a limited time |
| `unit_net_members` | For each rule with the list of a net: each object that KiCad can name gives one list, and one more object gives a new finding. For each kind of comparison: a changed net, an equal net and a net that is not sure. Also a net with 10,000 objects in a limited time, 8,192 findings, and pins on other sheets |
| `unit_rule_inputs` | One project with a finding of each rule. Each change of an input makes the findings of exactly the rules new that read it, a change far away makes none new, and the same project gives the same findings. Also the table of the rules in this document, and the text variables |
| `unit_net_property` | Random small projects and changes. If the faulty objects of a rule are not the same, the rule has a new or a fixed finding. The test prints the seed of a failure |
| `installed_drawings` | After a failure or a timeout of the rules check, the next command of KiCad gets the sheet of the user |
| `installed_findings_real_kicad` | KiCad 10.0.9: the same preview and the same expectation in each run, a new finding for another unit off the grid and for another name on a net, and one more object on a net with a finding of each rule |
| `installed_files_real_kicad` | KiCad 10.0.9: a backup, a cache or a record of Copperline changes no finding of a library, and a change of the library of the symbol does |
| `installed_states_real_kicad` | KiCad 10.0.9: an object that is already on the net gets the fault, two sheet files with equal UUIDs, a text variable in a name, one more missing unit, one more unresolved variable, a member of a bus without an entry, labels without a UUID, and five projects of `unit_net_property` |
| `unit_expectation` | The file, its digest and its limits |
| `unit_schematic_random` | The expectation of random designs has the nets of the circuit, in each order of the input |
| `installed_schematic_check` | The command with recorded answers: each failure of a tool, each kind of incomplete result, a German report, settings that hide a finding, units that differ by a symbol, a sheet or a rule area, a directory for temporary files in the project, and a signal |
| `installed_upgrade_check` | The verdicts of an upgrade and the rules for evidence |
| `installed_schematic_real_check` | KiCad 10.0.9: labels on wrong nets that KiCad accepts, a new annotation, parts that are not fitted, an absent sheet, a project of ten sheets, settings that hide a finding, a change of a second unit, units that differ by a sheet or a rule area, and an upgrade from an older format |
| `installed_schematic_real_kicad`, `_local`, `_numbers`, `_detail` | KiCad 10.0.9 reads from a generated project what the plan says |
| `fuzz_replay` | The four new readers |
