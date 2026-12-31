# Schematic generation

`copperline generate schematic` writes an editable KiCad 10 project from a prebuilt Circuit JSON file and reviewed part records. It works offline. It does not change the installed libraries, the input or an earlier revision.

**The project is a draft for a reviewer. It is not an approval.** Nobody reviewed the readability of the placement. See [schematic layout](schematic-layout.md).

```sh
copperline generate schematic <plan.json> --output <new-directory>
copperline generate schematic <plan.json> --output <new-directory> --previous <project-directory>
copperline generate schematic <plan.json> --output <new-directory> --previous <project-directory> \
  --local-symbols keep|replace --review <digest>
```

The command uses the same toolchain discovery and trusted machine settings as [the inspection CLI](inspect-cli.md): `KICAD_CLI`, `KICAD_SHARE` and `COPPERLINE_KICAD_TIMEOUT_MS`. It is not available through [MCP](mcp-server.md): no MCP tool makes a project from a Circuit JSON file. The tool `edit_board` writes a changed copy of a project to a new directory, as a [preview of board edits](board-edits.md).

| Exit | Meaning |
| ---: | --- |
| 0 | The project was compared with the input and published. |
| 1 | Internal error or output error. |
| 2 | Invalid input or a refused design. Nothing was published. |
| 3 | A part has no usable evidence, or a [decision about local symbols](#later-revisions) is necessary. Nothing was published. |
| 5, 6, 7 | Tool failure, timeout, or missing or unsupported installation. |

## Input

The plan joins the circuit to the part records. The Circuit JSON file gives the components, pins, nets and groups. See [Circuit JSON](circuit-json.md). Each part record gives the pins, the package and the evidence. See [Part evidence](part-evidence.md). There is an example in [the fixtures](../fixtures/schematic/dual-switch.plan.json). To use it, copy its circuit and its two records into the directory of the plan.

| Member | Content |
| --- | --- |
| `schema` | `copperline.schematic-plan.v1` |
| `project` | The name of the project and of its root sheet |
| `circuit` | The Circuit JSON file |
| `revision` | Optional. The revision for the title block of each sheet: one line with 1 to 31 bytes |
| `parts` | `id`, `record` and optional `reviewed` (a reviewed binding, as for `check part --reviewed`) |
| `components` | `component` (`source_component_id`), `part`, `fitted`, optional `reference`, `value` and [`overrides`](#part-numbers-and-values-of-the-circuit) |
| `sheets` | Optional. `file` (the name without an extension), `instances`, and optional `title` and `labels` |
| `no_connects` | Optional. `source_port_id` of each pin that stays open on purpose |
| `power_flags` | Optional. Each net that gets a `PWR_FLAG` |
| `layouts` | Optional. The style, the paper, the functional groups and the engineering notes of a sheet. See [schematic layout](schematic-layout.md). |
| `overview` | Optional. The roles and the order of the blocks of an [overview](schematic-overview.md) |

Paths are relative to the directory of the plan and stay in it. An unknown or repeated member is an error. Each component of the circuit needs one entry, and each entry must be used. `fitted` is always necessary, because Copperline does not guess it. 
### Part numbers and values of the circuit

Copperline reads the part numbers and the values that the circuit states for a component. A conflict stops the command. It is never only a note.

| Statement of the circuit | Comparison |
| --- | --- |
| `manufacturer_part_number` | Must be equal to the orderable identifier of the part record. If not: `part_number_conflict`. |
| `resistance`, `capacitance`, `inductance`, `frequency` | Must be the same number as the value of the project. If not: `value_conflict`. |
| `display_resistance`, `display_capacitance`, `display_inductance`, `display_frequency`, `display_value` | Must be the same text or the same number as the value. If not: `value_conflict`. |
| `supplier_part_numbers`, `voltage`, `current`, `capacity`, `voltage_rating_volts`, `current_rating_amps`, `max_voltage_rating`, `max_current_rating`, `max_resistance`, `load_capacitance`, `equivalent_series_resistance`, `display_max_resistance`, `display_load_capacitance` | **Not compared.** The plan and the part record have no field for them. The report shows each one with `not_compared`. |

The value of a component comes from the first of these sources that states one. `value_source` in the report names it.

1. `value` in the plan (`plan`).
2. The one number of `resistance`, `capacitance`, `inductance` and `frequency` (`circuit`).
3. The one text of `display_resistance`, `display_capacitance`, `display_inductance` and `display_frequency` (`circuit`).
4. `display_value` (`circuit`).
5. The orderable identifier of the part (`part`).

Two statements in step 2 or step 3 need a value in the plan (`ambiguous_value`).

If the number of step 2 or the text of step 3 is the amount of a display text with more text, the full display text is the value. Thus `10000` with `10k 1%` gives `10k 1%`.

The conversion of a number is exact:

- Copperline moves the decimal point and keeps each digit. `10000` becomes `10k`, and `12345` becomes `12.345k`.
- There is one exception, for the noise of a program that calculates with binary numbers. A JSON number with 16 digits or more becomes a decimal of 12 digits or less, if the two are the same `double` or the next one. Thus `9.999999999999999e-06` becomes `10u`. The difference is less than 1 in 10<sup>15</sup>. A number with fewer digits, a text and a number that is further away keep each digit: `4.69999999999e-6` becomes `4.69999999999u`.
- The prefixes are `p`, `n`, `u`, `m`, `k`, `M` and `G`. The number before the prefix is from 1 to 999, except below 1 p and above 999 G.
- Only a frequency gets a unit: `16MHz`. A resistance, a capacitance and an inductance get none, as is usual in KiCad.
- A negative number, an exponent that is too large and more than 64 digits give `unsupported_value`.

A comparison of two values uses the complete texts:

- `4k7`, `4.7k`, `4700` and `4.7 kohm` are the same amount. If both values have a unit, the units must be the same.
- The text after the amount is a list of words. A space, `/` or a comma with a space separates them. A number with `V`, `A`, `W` or `%` is a voltage, a current, a power or a tolerance, and it compares as a number: `50V` is `50 V`, and `1%` is `±1%`. Each other word must have the same bytes, for example `X7R`. Two ratings of different kinds can have any order. All other words keep their order.
- `1/4W` and `1/4 W` are 0.25 W, and `1/4` is the number 0.25. In `1/50V` the amount is 1 and the voltage is 50 V. An amount in `V`, `A`, `W` or `%` does not agree with a number without the unit.

| Result | Meaning |
| --- | --- |
| `used` | The statement is the source of the value. |
| `equal` | The amount and all of the text agree. |
| `amount_only` | The amounts agree, and only one side has a text after it, for example a tolerance. The list `amount_only` in the report gives the component, both texts, the side and the text that nothing compared. |
| `overridden` | The plan states another value, with a reason. |
| `not_compared` | Nothing in the plan or the part record compares with this statement. |

Two different amounts, or two different texts after them, are a `value_conflict`: `100nF 16V` does not agree with `100n/50V`. If Copperline cannot read an amount, only the same text is equal.

To use a different value or part number on purpose, state it in the plan:

```json
"overrides": [
  { "field": "manufacturer_part_number", "circuit": "LM2904P", "reason": "The stock of the LM2904P ended" }
]
```

- `circuit` must be the text that the circuit has. If the circuit changes, the override is `stale_override`.
- An override without a difference is `unused_override`.
- `overrides` in the report lists each one with the component, the field, both values and the reason. The reason is a text of the author of the plan. Copperline does not check it.

**The importer does not check the other fields of the circuit.** `do_not_connect` and `must_be_connected` on a pin have no effect: use `no_connects` in the plan. Also `requires_power`, `is_power`, `ftype`, `port_hints`, `internally_connected_source_port_ids` (only an empty list is accepted) and each other field in [Ignored fields](circuit-json.md#ignored-fields) are not compared.

### Sheets

- The root sheet is the group path `/`. Each other group that contains components is a sheet. Its path is the path of the group, for example `/CH_A/FILTER`.
- Two groups use one sheet file only if one entry of `sheets` lists both in `instances`. All instances must have the same parts, values, fitted states and connections. If they do not, the command refuses the plan (`sheet_instances_differ`).
- `labels` gives a net of the sheet a name: `name`, and a `component` and `pin` of the first instance. `pin` is the physical number: `1`, or a text such as `"A1"`. Without an entry, a net that is the same in each instance keeps its name. Another net gets the name of its first pin, for example `R1_2`.
- A name that only one component of the circuit has is its reference. A name that several components have gets the page number of the sheet before its own number, also on the root sheet, which is page 1: `R1` becomes `R101` on the root sheet and `R201` on page 2. A number from 100 gets the page number times 100,000: `R100` on page 2 becomes `R200100`. State `reference` to select another one. Two equal references are refused.

### Pins

- A connected pin is on its net. An open pin gets a no-connect mark only if `no_connects` or the part record says that it is not used. Each other open pin stays open, and the report lists it in `open_pins`.
- The physical pin number joins the circuit, the part record and the symbol. For a number such as `A1`, the circuit needs a [`copperline_pin_numbers`](circuit-json.md#physical-pin-numbers) record. Without the record, the number is the decimal text of `pin_number`, and a part with other numbers is refused (`unknown_pin`).
- The order of pins puts `A2` before `A10`. In the report, `pin` is a number, or a text if the circuit has the record.
- A pin with a no-connect statement and a net is refused. Two pins at one point of a symbol must be on the same net.
- Pins at one point of a symbol (stacked pins) can also be open. They must then all be open with the same statement, or have the type `no_connect`. One mark is on the point. KiCad gives each pin of the type `no_connect` its own net, also at one point, so its netlist lists these pins one by one.
- Some stock symbols write several physical numbers as one text, for example `[3,9]`. The project keeps this text as the identity of the pin, and the report and the comparison use each physical number.

## Symbols

Each part gets the [part check](part-evidence.md) first.

| Outcome of the check | Symbol |
| --- | --- |
| `verified_match` | The official symbol without a change. The sheet has the same definition as the library. There is no local copy. A derived symbol becomes one flat definition, as KiCad does it. |
| `confirmed_miss` | A symbol from the part record, in the project library `Copperline_Local`. |
| Each other result | Refused: `part_not_resolved`. The subject gives the part and the reason of the check. |

If a miss rests on a reviewed rejection, `miss_basis` is `reviewed_rejection`. The report and the description of the symbol name the reviewer and say that the identity is not verified.

A generated symbol has each pin of the record and no other pin. Pins are grouped by function on the 1.27 mm grid: supplies at the top and bottom, inputs at the left, outputs at the right. Each unit of the record is a unit of the symbol, and the supply can be its own unit. The number, name, electrical type, unit, polarity and exposed pad come from the record. The part record cannot state alternate functions, so a generated symbol has none.

The same comparison with the record accepts a stock symbol and a generated symbol. `copperline-pins.json` shows both sides of it for each pin. If `kicad-cli` can draw the symbols, `copperline-review` has one SVG file for each unit. Otherwise `drawings.status` is `not_available`, with the reason: `directory_failed`, `kicad_cli_failed`, `no_drawing` or `drawing_unreadable`. The drawings are not necessary for the result. Copperline removes the time that KiCad writes in a drawing, and `drawings.files` in the manifest has the name and the hash of each one.

## Output

| File | Content |
| --- | --- |
| `<project>.kicad_pro`, `<project>.kicad_sch` | The project and the root sheet |
| `<sheet>.kicad_sch` | One file for each different child sheet |
| `Copperline_Local.kicad_sym`, `sym-lib-table` | Only with a local symbol. The table path starts with `${KIPRJMOD}`. |
| `copperline-generated.kicad_sym` | Only with a generated symbol. The definitions as Copperline generated them, to show later edits. No table names this file, and KiCad does not use it. Do not edit it. |
| `copperline-schematic.json` | The manifest: input hashes, installation, parts with evidence, components, sheets with the state of their [pin index](schematic-layout.md#pin-index), checks and file hashes. `revision` is `null` if the plan does not state it. |
| `copperline-pins.json` | The pin comparison |
| `copperline-review/` | The drawings, if available |
| `copperline-toolchain.json` | The [toolchain selection](inspect-cli.md) |

The files have no absolute path and no time. Lines end with one line feed. The same input gives the same bytes, and the order of the input makes no difference.

The output directory must not exist, and it must not be in the installed KiCad libraries (`invalid_destination`). Copperline compares the identities of the directories, not the texts of the paths. Thus a symbolic link, a junction, a short name or other letters of a path do not hide a library. The protected directories are [the share directories](inspect-cli.md#commands-that-need-the-complete-search) of each installation and of `KICAD_SHARE`, their `symbols`, `footprints`, `template` and `3dmodels` directories, and the directory of each library in the installed tables. A table row that Copperline cannot resolve has no known directory and is not protected. If one of these directories or a library of an installation is there but cannot be examined, for example a library link without a target, Copperline does not know what it protects, and it refuses each destination. A `3dmodels` link without a target adds nothing. A table only adds the libraries that are behind a link. An installation without a share directory, without a table, or with a table that cannot be read, such as one of KiCad 9, is permitted. If [the search for installations](inspect-cli.md#commands-that-need-the-complete-search) reached a limit, Copperline does not know all libraries, and it refuses each destination with `limit_exceeded`, also with `KICAD_CLI`. After the check, Copperline opens the parent directory and compares its identity again (`write_failed` for another directory). The [round trip](roundtrip-cli.md) uses the same check.

Copperline writes all files to `<output>.copperline-stage`, reads the sheets and the library again, and then renames the directory. After a failure it removes the staging directory. An earlier revision stays as it was.

### Comparison before publication

Copperline finds the nets again from the staged files: wires, junctions, labels, sheet pins and power symbols. Then it compares these items with the input:

- Each sheet instance, component, unit, reference, value, footprint, manufacturer, part number and fitted state.
- Each pin of each net. No net is divided and no two nets are joined.
- Each open pin, no-connect mark and power flag.
- Each embedded definition, with the design and again with the installed library file.
- The use flags of each symbol (`in_bom`, `on_board`, `exclude_from_sim`, `in_pos_files`). They come from the library.
- No element that the input does not have: an additional symbol, no-connect mark, label or hierarchical label is a difference.
- Unique identifiers.

`readback` gives the counts. A difference is `readback_mismatch`. It stops the command and is a defect of Copperline. A library that changed during the run gives `symbol_changed`.

The reader and the writer are separate code, but they share the S-expression tokenizer, the text functions and the library reader. An error in one of these can stay hidden. The tests with KiCad 10.0.9 do not have this limit.

This reader is not an electrical rules check. It accepts only the elements that Copperline writes. It refuses buses, groups and turned symbols (`sheet_unsupported`), a sheet pin without a label in its sheet (`sheet_pin_without_port`), and three wire ends at one point without a junction (`unclear_contact`).

### Upgrade of an older project

To use a project of KiCad 9 or earlier, convert a copy of it with [`roundtrip --convert`](roundtrip-cli.md#format-conversion-copy-k3). It converts the sheets and the local symbol libraries. Then compare the copy with its source: [`check upgrade`](schematic-check.md#upgrade-a-project).

### Stable identifiers

Each identifier is a version 5 UUID with the namespace `6f1d3a52-8c47-4b0e-9a61-2d7c40e8b913`. The name is this list, joined by line feeds: `copperline.schematic.v1`, the project, the kind of the element, and its identity. The identity has the first instance of the sheet, the component or net, the unit and the pin. It has no position. A new placement or another component does not change an identifier. Another project name does.

### Text

Quotation marks and backslashes are escaped. Overbars (`~{RESET}`) stay as they are. The character `/` in a net name becomes `{slash}`, because KiCad reads it as a sheet separator. The text must be UTF-8. These texts are refused:

- Control characters, text variables (`${...}`, `@{...}`) and KiCad escape tokens (`unsupported_text`).
- An escape token is for example `{slash}` or `{dollar}`.
- Net names that KiCad reads as a bus, for example `D[0..7]` or `{A B}` (`unsupported_net_name`).

File names use the letters, digits, `-` and `_` that all systems accept. Names that Windows reserves, and two names that differ only in case, are refused.

## Later revisions

Use `--previous` with the directory of the earlier revision. Copperline reads its manifest and its project library. **It does not read the earlier sheets. Edits in them are not in the new directory.** To put the new design into the edited project and keep the edits, use [`copperline eval`](edits.md#put-a-new-design-into-an-edited-project).

An editor or Git on Windows can change the line ends of the project library. That is not an edit: Copperline compares symbols without white space, the edits of a person stay, and the new library has line feeds.

If nothing changed, the earlier local symbol stays as it is, also after an edit by hand. `edited_after_generation` is then `true`. The symbol must still agree with the part record.

A change gives a preview with exit 3, and nothing is written. Copperline finds an earlier part by its manufacturer and part number, and then by the library ID of its symbol. Thus a corrected manufacturer text does not lose an edit. `changes.items` shows the earlier and the current value:

| `item` | Change |
| --- | --- |
| `manufacturer`, `orderable_id` | Another text for the part that uses this local symbol |
| `part_removed` | The part of an earlier local symbol is not in the plan |
| `unused_symbol_missing` | A symbol that was kept without a part is not in the earlier library |
| `part_record` | The content of the part record behind a local symbol |
| `miss_basis` | The reason for the confirmed miss |
| `stock_symbol_available` | The installation now has a compatible stock symbol |
| `stock_symbol_missing` | The earlier stock symbol is not compatible or not installed |
| `stock_symbol`, `stock_definition` | Another stock symbol, or another definition of it. The preview has only the hashes, because Copperline does not keep the earlier stock definition. |
| `local_symbol` | The earlier local symbol is missing or does not agree with the record |

`changes.symbols` describes each earlier local symbol that a decision can remove:

| Member | Content |
| --- | --- |
| `edited_after_generation` | `true` if the current definition differs from the generated one |
| `current_hash`, `generated_hash` | The definition in the project library now, and as it was generated |
| `edit` | What the edit changed: each field, pin, unit and other statement, with `before` and `after`. It is `null` if `copperline-generated.kicad_sym` is missing or has another hash. |
| `replacement_id`, `replacement_hash`, `replacement` | The symbol that `replace` would use, and each change from the current one. They are `null` if the part left the plan. `replacement` is also `null` if the current symbol cannot be read. |

Copperline compares complete texts. Each list has at most 128 items, and `count` is the full number. A text of more than 255 bytes is shown as the part around the first difference, with `...` for each part that was cut, and `excerpt` is then `true`. `complete` is `true` only if the list has all items and no excerpt. A repeated field or statement is compared with the one at the same place.

Examine the preview, and then run the command again with `--review <changes.digest>` and one of these options:

- `--local-symbols keep` keeps each earlier local symbol. The symbol of a removed part stays in the library, and `kept_symbols` in the manifest lists it. A later revision with this part uses it again.
- `--local-symbols replace` uses the current stock symbol or generates the symbol again. It removes the symbol of a removed part.

Both use the current stock symbol for a part that was not local. The digest covers the changes and the hashes of the current definitions. A later edit of the symbol, or another change, gives `stale_review`. A decision without a change gives `nothing_to_review`. **The digest does not show who decided, and it is not an approval.**

## Refusals

`error.reason` gives the code. `error.subject` gives the object, or the place in the plan.

| Group | Codes |
| --- | --- |
| Plan | `invalid_json`, `unsupported_schema`, `missing_field`, `unsupported_field`, `duplicate_field`, `malformed_field`, `invalid_value`, `invalid_path`, `invalid_file_name`, `invalid_reference`, `unsupported_text`, `limit_exceeded`, `duplicate_part`, `duplicate_component`, `duplicate_instance`, `unknown_part`, `unsupported_override`, `duplicate_override` |
| Plan and circuit | `missing_component`, `unknown_component`, `unused_part`, `unknown_port`, `unknown_net`, `unknown_label`, `unknown_instance`, `duplicate_reference`, `duplicate_sheet`, `duplicate_label`, `duplicate_no_connect`, `duplicate_power_flag`, `ambiguous_label`, `unsupported_label`, `recursive_sheet`, `sheet_name_conflict`, `sheet_name_limit`, `sheet_instances_differ`, `sheet_too_large`, `power_flag_conflict`, `no_connect_conflict`, `net_without_pins`, `unsupported_net_name`, `empty_design` |
| Values of the circuit | `part_number_conflict`, `value_conflict`, `ambiguous_value`, `unsupported_value`, `unsupported_text`, `stale_override`, `unused_override` |
| Part and circuit | `part_not_resolved`, `generation_not_permitted`, `duplicate_part_record`, `unknown_pin`, `missing_pin`, `unit_mapping_conflict` |
| Symbol | `symbol_not_available`, `symbol_changed`, `symbol_not_compatible`, `unsupported_symbol`, `missing_symbol_pin`, `unknown_symbol_pin`, `hidden_power_pin`, `stacked_pins_conflict`, `library_name_conflict`, `local_symbol_missing`, `local_symbol_not_usable`, `duplicate_local_symbol` |
| Earlier revision | `invalid_previous`, `nothing_to_review`, `stale_review` |
| Files | `unreadable_input`, `invalid_destination`, `destination_exists`, `staging_exists`, `write_failed`, `publish_failed`, `cleanup_failed`, `toolchain_changed` |
| Comparison before publication | `readback_mismatch`, `sheet_missing`, `sheet_malformed`, `sheet_unsupported`, `sheet_pin_without_port`, `unclear_contact` |

The circuit file can also give each code of the [importer](circuit-json.md), the toolchain each code of [the inspection CLI](inspect-cli.md), and the command line the usage error of the other commands.

A hidden power input is refused, because KiCad connects it to a global net that the circuit does not show.

## Limits

| Item | Limit |
| --- | ---: |
| Parts, `sheets` entries | 64 each |
| Instances in `sheets` | 128 |
| Labels in `sheets` | 512 |
| Symbol pins of all parts | 16,384 |
| Nets of all sheets | 4,096 |
| Embedded definitions | 8 MiB |
| One sheet file | 16 MiB |
| Statements of part numbers and values in the circuit | 4,096, and 64 for one component |
| `overrides` of all components | 1,024 |
| Components, pins and nets of the circuit | 512, 2,048 and 512 |
| Name of the output directory | 110 bytes, because a name has at most 127 bytes and the suffix `.copperline-stage` has 17. A name of 111 to 127 bytes gives `limit_exceeded` before a file is written. |
| Manifest | 8 MiB. Copperline refuses a design with a larger one before it writes a file (`limit_exceeded`). |

The limits of the circuit are those of [Circuit JSON](circuit-json.md).

`copperline inspect` and `copperline roundtrip` read each project within these limits: they accept 256 sheets, 2,048 symbols and 16 MiB for one sheet file. Their [limits](inspect-cli.md#budgets-and-validation) can be smaller for a project that this command did not write. The [round trip](roundtrip-cli.md#budgets) copies at most 64 MiB and 256 files.

## What the command does not check

The report lists these items in `not_checked`:

- Who wrote a reviewed statement.
- The statements of the circuit with the result `not_compared`: supplier numbers, ratings and secondary values.
- All other fields of the circuit that Copperline does not read, for example `do_not_connect`.
- Alternate pin functions.
- Edits in the sheets of an earlier revision.
- The electrical rules. Make an expectation from the same plan and run [`check schematic`](schematic-check.md).
- Readability.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic` | Identifiers against Python, text rules, plan errors and limits, refused designs, generated symbols, derived symbols, the exact conversion and the complete comparison of values, the comparison of symbol definitions, and large manifests |
| `unit_schematic_read` | Each removed, moved or changed element of the sheets gives a difference. The reader finds the nets that KiCad finds. |
| `unit_schematic_random` | Random hierarchies, with stacked connected and open pins, stay equal to the input. The order of the input makes no difference. |
| `installed_schematic` | The command with the synthetic libraries: output, refusals, failures of each write step, and a design with 512 components in 128 sheet instances |
| `installed_schematic_review` | Kept, edited, changed, renamed, removed and replaced local symbols (S9), other line ends, and an edit after the preview or during the operation |
| `installed_schematic_real_kicad` | A stock design with KiCad 10.0.9: netlist, electrical rules, re-save and drawings |
| `installed_schematic_real_local` | A local symbol with KiCad 10.0.9: move to a clean profile (S8), kept symbol (S9), and the upgrade of a project with KiCad 9 sheets, library and tables (K3) |
| `installed_schematic_real_numbers` | A stock symbol and a generated symbol with numbers such as `A12`, and stock symbols with stacked pins, with KiCad 10.0.9: netlist, electrical rules and re-save |
| `unit_schematic_overview`, `installed_schematic_real_overview` | See [Schematic overview](schematic-overview.md#tests) |
| `fuzz_replay` | The plan, manifest and sheet readers |
