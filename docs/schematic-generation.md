# Schematic generation

`copperline generate schematic` writes an editable KiCad 10 project from a prebuilt Circuit JSON file and reviewed part records. It works offline. It does not change the installed libraries, the input or an earlier revision.

**The project is a draft for a reviewer. It is not an approval.** The placement is simple and nobody reviewed its readability.

```sh
copperline generate schematic <plan.json> --output <new-directory>
copperline generate schematic <plan.json> --output <new-directory> --previous <project-directory>
copperline generate schematic <plan.json> --output <new-directory> --previous <project-directory> \
  --local-symbols keep|replace --review <digest>
```

The command uses the same toolchain discovery and trusted machine settings as [the inspection CLI](inspect-cli.md): `KICAD_CLI`, `KICAD_SHARE` and `COPPERLINE_KICAD_TIMEOUT_MS`. It is not available through [MCP](mcp-server.md), because that server is read-only.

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
| `parts` | `id`, `record` and optional `reviewed` (a reviewed binding, as for `check part --reviewed`) |
| `components` | `component` (`source_component_id`), `part`, `fitted`, optional `reference` and `value` |
| `sheets` | Optional. `file` (the name without an extension), `instances`, and optional `title` and `labels` |
| `no_connects` | Optional. `source_port_id` of each pin that stays open on purpose |
| `power_flags` | Optional. Each net that gets a `PWR_FLAG` |

Paths are relative to the directory of the plan and stay in it. An unknown or repeated member is an error. Each component of the circuit needs one entry, and each entry must be used. `fitted` is always necessary, because Copperline does not guess it. Without `value`, the value is the orderable identifier of the part.

### Sheets

- The root sheet is the group path `/`. Each other group that contains components is a sheet. Its path is the path of the group, for example `/CH_A/FILTER`.
- Two groups use one sheet file only if one entry of `sheets` lists both in `instances`. All instances must have the same parts, values, fitted states and connections. If they do not, the command refuses the plan (`sheet_instances_differ`).
- `labels` gives a net of the sheet a name: `name`, and a `component` and `pin` of the first instance. `pin` is the physical number: `1`, or a text such as `"A1"`. Without an entry, a net that is the same in each instance keeps its name. Another net gets the name of its first pin, for example `R1_2`.
- A component of the root sheet keeps its name as the reference. A component of another sheet gets the page number and its own number: `R1` on page 2 becomes `R201`. State `reference` to select another one. Two equal references are refused.

### Pins

- A connected pin is on its net. An open pin gets a no-connect mark only if `no_connects` or the part record says that it is not used. Each other open pin stays open, and the report lists it in `open_pins`.
- The physical pin number joins the circuit, the part record and the symbol. For a number such as `A1`, the circuit needs a [`copperline_pin_numbers`](circuit-json.md#physical-pin-numbers) record. Without the record, the number is the decimal text of `pin_number`, and a part with other numbers is refused (`unknown_pin`).
- The order of pins puts `A2` before `A10`. In the report, `pin` is a number, or a text if the circuit has the record.
- A pin with a no-connect statement and a net is refused. Two pins at one point of a symbol must be on the same net.

## Symbols

Each part gets the [part check](part-evidence.md) first.

| Outcome of the check | Symbol |
| --- | --- |
| `verified_match` | The official symbol without a change. The sheet has the same definition as the library. There is no local copy. A derived symbol becomes one flat definition, as KiCad does it. |
| `confirmed_miss` | A symbol from the part record, in the project library `Copperline_Local`. |
| Each other result | Refused: `part_not_resolved`. The subject gives the part and the reason of the check. |

If a miss rests on a reviewed rejection, `miss_basis` is `reviewed_rejection`. The report and the description of the symbol name the reviewer and say that the identity is not verified.

A generated symbol has each pin of the record and no other pin. Pins are grouped by function on the 1.27 mm grid: supplies at the top and bottom, inputs at the left, outputs at the right. Each unit of the record is a unit of the symbol, and the supply can be its own unit. The number, name, electrical type, unit, polarity and exposed pad come from the record. The part record cannot state alternate functions, so a generated symbol has none.

The same comparison with the record accepts a stock symbol and a generated symbol. `copperline-pins.json` shows both sides of it for each pin. If `kicad-cli` can draw the symbols, `copperline-review` has one SVG file for each unit. Otherwise `drawings.status` is `not_available`, with the reason. The drawings are not necessary for the result.

## Output

| File | Content |
| --- | --- |
| `<project>.kicad_pro`, `<project>.kicad_sch` | The project and the root sheet |
| `<sheet>.kicad_sch` | One file for each different child sheet |
| `Copperline_Local.kicad_sym`, `sym-lib-table` | Only with a local symbol. The table path starts with `${KIPRJMOD}`. |
| `copperline-schematic.json` | The manifest: input hashes, installation, parts with evidence, components, sheets, checks and file hashes |
| `copperline-pins.json` | The pin comparison |
| `copperline-review/` | The drawings, if available |
| `copperline-toolchain.json` | The [toolchain selection](inspect-cli.md) |

The files have no absolute path and no time. Lines end with one line feed. The same input gives the same bytes, and the order of the input makes no difference.

The output directory must not exist. Copperline writes all files to `<output>.copperline-stage`, reads the sheets and the library again, and then renames the directory. After a failure it removes the staging directory. An earlier revision stays as it was.

### Comparison before publication

Copperline finds the nets again from the staged files: wires, junctions, labels, sheet pins and power symbols. Then it compares these items with the input:

- Each sheet instance, component, unit, reference, value, footprint, manufacturer, part number and fitted state.
- Each pin of each net. No net is divided and no two nets are joined.
- Each open pin, no-connect mark and power flag.
- Each embedded definition, and no element that the input does not have.
- Unique identifiers.

`readback` gives the counts. A difference is `readback_mismatch`. It stops the command and is a defect of Copperline.

This reader is not an electrical rules check. It accepts only the elements that Copperline writes: it refuses buses, groups and turned symbols, and three wire ends at one point without a junction (`unclear_contact`).

### Stable identifiers

Each identifier is a version 5 UUID with the namespace `6f1d3a52-8c47-4b0e-9a61-2d7c40e8b913`. The name is this list, joined by line feeds: `copperline.schematic.v1`, the project, the kind of the element, and its identity. The identity has the first instance of the sheet, the component or net, the unit and the pin. It has no position. A new placement or another component does not change an identifier. Another project name does.

### Text

Quotation marks and backslashes are escaped. Overbars (`~{RESET}`) stay as they are. The character `/` in a net name becomes `{slash}`, because KiCad reads it as a sheet separator. The text must be UTF-8. These texts are refused:

- Control characters, text variables (`${...}`, `@{...}`) and KiCad escape tokens (`unsupported_text`).
- Net names that KiCad reads as a bus, for example `D[0..7]` or `{A B}` (`unsupported_net_name`).

File names use the letters, digits, `-` and `_` that all systems accept. Names that Windows reserves, and two names that differ only in case, are refused.

## Later revisions

Use `--previous` with the directory of the earlier revision. Copperline reads its manifest and its project library. **It does not read the earlier sheets. Edits in them are not in the new project** ([issue #17](https://github.com/Gopalzz-work/copperline/issues/17)).

If nothing changed, the earlier local symbol stays as it is, also after an edit by hand. `edited_after_generation` is then `true`. The symbol must still agree with the part record.

A change gives a preview with exit 3, and nothing is written. `changes.items` shows the earlier and the current value:

| `item` | Change |
| --- | --- |
| `part_record` | The content of the part record behind a local symbol |
| `miss_basis` | The reason for the confirmed miss |
| `stock_symbol_available` | The installation now has a compatible stock symbol |
| `stock_symbol_missing` | The earlier stock symbol is not compatible or not installed |
| `stock_symbol`, `stock_definition` | Another stock symbol, or another definition of it |
| `local_symbol` | The earlier local symbol is missing or does not agree with the record |

Examine the preview, and then run the command again with `--review <changes.digest>` and one of these options:

- `--local-symbols keep` keeps each earlier local symbol.
- `--local-symbols replace` uses the current stock symbol or generates the symbol again.

Both use the current stock symbol for a part that was not local. The digest shows that the decision is about these changes (`stale_review` if it is not). **It does not show who decided, and it is not an approval.**

## Refusals

`error.reason` gives the code. `error.subject` gives the object, or the place in the plan.

| Group | Codes |
| --- | --- |
| Plan | `invalid_json`, `unsupported_schema`, `missing_field`, `unsupported_field`, `duplicate_field`, `malformed_field`, `invalid_value`, `invalid_path`, `invalid_file_name`, `invalid_reference`, `unsupported_text`, `limit_exceeded`, `duplicate_part`, `duplicate_component`, `duplicate_instance`, `unknown_part` |
| Plan and circuit | `missing_component`, `unknown_component`, `unused_part`, `unknown_port`, `unknown_net`, `unknown_label`, `unknown_instance`, `duplicate_reference`, `duplicate_sheet`, `duplicate_label`, `duplicate_no_connect`, `duplicate_power_flag`, `ambiguous_label`, `unsupported_label`, `recursive_sheet`, `sheet_name_conflict`, `sheet_name_limit`, `sheet_instances_differ`, `power_flag_conflict`, `no_connect_conflict`, `net_without_pins`, `unsupported_net_name`, `empty_design` |
| Part and circuit | `part_not_resolved`, `generation_not_permitted`, `duplicate_part_record`, `unknown_pin`, `missing_pin`, `unit_mapping_conflict` |
| Symbol | `symbol_not_available`, `symbol_changed`, `symbol_not_compatible`, `unsupported_symbol`, `missing_symbol_pin`, `unknown_symbol_pin`, `hidden_power_pin`, `stacked_pins_conflict`, `library_name_conflict`, `local_symbol_missing`, `local_symbol_not_usable` |
| Files | `unreadable_input`, `invalid_previous`, `invalid_destination`, `destination_exists`, `staging_exists`, `write_failed`, `publish_failed`, `cleanup_failed`, `toolchain_changed`, `readback_mismatch` |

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
| Earlier manifest | 262,144 bytes |

The limits of the circuit are those of [Circuit JSON](circuit-json.md).

`copperline inspect` and `copperline roundtrip` read each project within these limits: they accept 256 sheets, 2,048 symbols and 16 MiB for one sheet file. Their [limits](inspect-cli.md#budgets-and-validation) can be smaller for a project that this command did not write. The [round trip](roundtrip-cli.md#budgets) copies at most 64 MiB and 256 files.

## What the command does not check

The report lists these items in `not_checked`:

- Who wrote a reviewed statement.
- The part numbers and values in the Circuit JSON file. The part record and the plan give the ones in the project.
- Alternate pin functions.
- Edits in the sheets of an earlier revision.
- The electrical rules. Run the check in KiCad.
- Readability.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic` | Identifiers against Python, text rules, plan errors and limits, refused designs, generated symbols and derived symbols |
| `unit_schematic_read` | Each removed, moved or changed element of the sheets gives a difference. The reader finds the nets that KiCad finds. |
| `unit_schematic_random` | Random hierarchies stay equal to the input. The order of the input makes no difference. |
| `installed_schematic` | The command with the synthetic libraries: output, refusals, failures of each write step |
| `installed_schematic_review` | Kept, edited, changed and replaced local symbols (S9) |
| `installed_schematic_real_kicad` | A stock design with KiCad 10.0.8: netlist, electrical rules, re-save and drawings |
| `installed_schematic_real_local` | A local symbol with KiCad 10.0.8: move to a clean profile (S8), kept symbol (S9) and upgrade of old sheets (K3) |
| `installed_schematic_real_numbers` | A stock symbol and a generated symbol with numbers such as `A12` with KiCad 10.0.8: netlist, electrical rules and re-save |
| `fuzz_replay` | The plan, manifest and sheet readers |
