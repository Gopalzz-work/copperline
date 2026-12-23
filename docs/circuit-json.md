# Offline Circuit JSON import

This document defines the documented Circuit JSON subset, the normalized connectivity graph, the error contract of the Circuit JSON importer, the offline inspection operation and its machine-readable report. The production C11 core, report writer, fixtures, CLI operation, CMake/CTest cases, CI evidence wiring and regression register are integrated. The MCP operation is the tool `inspect_circuit_json` of the [MCP server](mcp-server.md).

The importer and inspection operation are offline. They do not execute TSX or any external program, do not use the network and do not write files. `cp_circuit_inspect_file` reads one bounded local input file through the platform adapter; the report writer writes only to the caller's `FILE *`. All validation stays active in release builds. The core uses fixed storage supplied by the caller. It has no dynamic allocation, no recursion, no variable-length array and no mutable global state.

## Document

The input is one UTF-8 JSON document. The root value is an array of record objects. A record object must have a string `type` field. Surrogate escape sequences in strings must be valid pairs; an unpaired surrogate returns `invalid_json`. For valid input, object field order and record order do not change the normalized result.

The importer fails closed on fields. An accepted record type accepts only `type`, the fields listed in its table row, the fields in [Part numbers and values](#part-numbers-and-values) and the fields listed for it in [Ignored fields](#ignored-fields). A `units` entry accepts only `unit` and `pins`. A `numbers` entry accepts only `pin_number` and `number`. Each other field returns `unsupported_construct` with an empty graph, because the graph could lose a connection or an identity. This includes a misspelled name such as `source_groupid`. The position and the JSON type of the field make no difference. A field from the table row of another record type returns `malformed_field`, unless the lists permit it. For fields valid for the record type, wrong JSON types, missing required fields and duplicate known fields are rejected. Floating-point and exponent forms are not accepted for integer fields.

### Accepted records

All identifier and name fields are nonempty printable ASCII tokens. A token has bytes 33 to 126 and has no double quote. Identifier fields and `source_group` names reject `/`. Component display names and net names accept `/`. An identifier can have at most 63 bytes. A name can have at most 127 bytes. A `source_group` name also rejects the names `.` and `..`. A record `type` is classified from its decoded string before token, ASCII and capacity checks as described below.

A required identifier field does not accept `null`; a `null`, missing, empty or wrong-type value returns `malformed_field`. Of the documented fields for accepted records, only `source_component.source_group_id`, `source_group.parent_source_group_id`, `subcircuit_id` and `parent_subcircuit_id` accept JSON `null`. A `null` or absent subcircuit field states nothing. For `source_component`, an absent or `null` `source_group_id` gives the root instance path `/`. For `source_group`, an absent or `null` `parent_source_group_id` makes a top-level group, while `source_group_id` is required and must be a nonempty identifier.

| Record | Required fields | Optional fields | Meaning |
| --- | --- | --- | --- |
| `source_group` | `source_group_id`, `name` | `parent_source_group_id`, `subcircuit_id`, `parent_subcircuit_id` | Hierarchy node. `source_group_id` is a required nonempty identifier and does not accept `null`. `parent_source_group_id` is optional: an absent or `null` value makes a top-level group. At most one group has no parent; it is the root group. A child path is `/<child>` below the root and `/<parent>/<child>` below other groups. |
| `source_component` | `source_component_id`, `name` | `source_group_id`, `subcircuit_id`, `unit_count` | One physical part instance. `name` is the display reference and can repeat. `source_group_id` is optional: an absent or `null` value gives the root instance path `/`. `unit_count` is an integer from 1 to 32; the default is 1. |
| `source_port` | `source_port_id`, `source_component_id`, `pin_number` | `name`, `subcircuit_id` | One physical pin of one component. `pin_number` is an integer from 1 to 9999 and is unique within its component. `name` is an ignored display label. Every component needs at least one port. |
| `source_net` | `source_net_id`, `name` | `member_source_group_ids`, `subcircuit_id` | One named net. Both the ID and the name must be unique. `member_source_group_ids` must be absent or an empty array. |
| `source_trace` | `source_trace_id`, `connected_source_port_ids`, `connected_source_net_ids` | `name`, `subcircuit_id` | Connects one port to one net. Each connection array must contain exactly one identifier. A port can have at most one trace. A port without a trace is an open pin. |
| `copperline_unit_mapping` | `source_component_id`, `units` | none | Explicit graphical-unit mapping for one component. See below. |
| `copperline_pin_numbers` | `source_component_id`, `numbers` | none | The physical pin numbers of one component, for example `A1`. See [Physical pin numbers](#physical-pin-numbers). |

`name` on a port or a trace is an ignored label, but it must be a valid name token.

### Subcircuit ownership

`source_group_id` and `parent_source_group_id` give the hierarchy and the instance paths. `subcircuit_id` and `parent_subcircuit_id` state the same ownership a second time. The importer never makes a path from them. It compares them with the hierarchy and rejects a document that contradicts itself. Record order and field order make no difference.

The *nearest subcircuit* of a group is the first `subcircuit_id` on the path from that group, inclusive, to the root. A plain group usually has no `subcircuit_id`, so its contents belong to the subcircuit around it.

| Stated field | Rule |
| --- | --- |
| `subcircuit_id` on a `source_group` | The ID of the nearest subcircuit of the parent makes the group a member of that subcircuit. Each other ID starts a subcircuit, and only one group can start it. |
| `parent_subcircuit_id` on a `source_group` | Must equal the nearest subcircuit of the parent group. |
| `subcircuit_id` on a `source_component` | Must equal the nearest subcircuit of its `source_group_id`. |
| `subcircuit_id` on a `source_port` | Must equal the nearest subcircuit of the group of its component. |
| `subcircuit_id` on a `source_net` or a `source_trace` | Must be a valid identifier. The graph has no owner for a net or a trace, so the owner is **not represented and not checked**. A net or a trace can connect ports of different subcircuits. |

- A different ID, or two groups that start the same subcircuit, returns `ambiguous_group`.
- An ID that the hierarchy cannot resolve returns `unsupported_construct`: a component ID without a `source_group_id`, a port ID on a component without a `source_group_id`, a `parent_subcircuit_id` without a `parent_source_group_id`, or a chain of groups that states no ID. A `null` group reference counts as absent.
- The root group can have a `subcircuit_id`. It cannot have a `parent_subcircuit_id`.
- `is_subcircuit` is ignored and is not compared with the IDs. A group with `is_subcircuit` and no `subcircuit_id` is treated as a plain group in these rules.

### Part numbers and values

A `source_component` can also have these fields. They do not change the components, pins, nets or identities. The graph keeps the exact text of each one, and [schematic generation](schematic-generation.md#part-numbers-and-values-of-the-circuit) compares or lists them. The inspection report does not show them.

| Type | Fields |
| --- | --- |
| Text | `manufacturer_part_number`, `display_resistance`, `display_capacitance`, `display_inductance`, `display_frequency`, `display_value`, `display_max_resistance`, `display_load_capacitance` |
| Number | `resistance`, `capacitance`, `inductance`, `frequency`, `voltage`, `current`, `capacity`, `voltage_rating_volts`, `current_rating_amps`, `max_voltage_rating`, `max_current_rating`, `max_resistance`, `load_capacitance`, `equivalent_series_resistance` |
| Object of arrays of text | `supplier_part_numbers`: the key is the supplier |

`null` states nothing. Another type, an empty text, control characters, more than 127 bytes or a repeated field returns `malformed_field`. More than 64 statements for one component or 4,096 for one document return `limit_exceeded`. The numbers have the units ohm, farad, henry, hertz, volt and ampere of the source format.

### Ignored fields

The importer accepts these fields and ignores their values, whatever the JSON type is. It accepts a repeated ignored field, because no value of it is used; only `internally_connected_source_port_ids` must be an empty array each time. They do not change the components, pins, nets or identities in the graph. The lists come from the types of the npm package `circuit-json` version 0.0.574 (`SourceComponentBase` and all of its `ftype` variants, `SourcePort` with `SourcePinAttributes`, `SourceTrace`, `SourceNet` and `SourceGroup`). A later package version can add a field. The importer rejects that field until it is reviewed and added here, to `permitted_keys` in `engine/src/circuit_json.c` and to the test.

| Record | Ignored fields |
| --- | --- |
| `source_group` | `is_subcircuit`, `default_schematic_length_unit`, `show_as_schematic_box`, `was_automatically_named` |
| `source_component` | `display_name`, `ftype`, `are_pins_interchangeable`, `channel_type`, `color`, `duty_cycle`, `fall_time`, `footprint_variant`, `gender`, `height`, `hole_diameter`, `material`, `max_decoupling_trace_length`, `mosfet_mode`, `pad_diameter`, `pad_shape`, `peak_to_peak_current`, `peak_to_peak_voltage`, `period`, `phase`, `pin_count`, `pin_variant`, `pulse_delay`, `pulse_width`, `rise_time`, `standard`, `transistor_type`, `wave_shape`, `wavelength`, `width` |
| `source_port` | `subcircuit_connectivity_map_key`, `port_hints`, `most_frequently_referenced_by_name`, `is_input`, `is_output`, `is_bidirectional`, `is_passive`, `can_use_tri_state`, `is_using_tri_state`, `can_use_open_collector`, `is_using_open_collector`, `can_use_open_emitter`, `is_using_open_emitter`, `is_gpio`, `highlight_color`, `must_be_connected`, `provides_power`, `requires_power`, `provides_ground`, `requires_ground`, `provides_voltage`, `requires_voltage`, `required_voltage_tolerance`, `do_not_connect`, `include_in_board_pinout`, `can_use_internal_pullup`, `is_using_internal_pullup`, `needs_external_pullup`, `can_use_internal_pulldown`, `is_using_internal_pulldown`, `needs_external_pulldown`, `can_use_open_drain`, `is_using_open_drain`, `can_use_push_pull`, `is_using_push_pull`, `should_have_decoupling_capacitor`, `recommended_decoupling_capacitor_capacitance`, `is_configured_for_i2c_sda`, `is_configured_for_i2c_scl`, `is_configured_for_spi_mosi`, `is_configured_for_spi_miso`, `is_configured_for_spi_sck`, `is_configured_for_spi_cs`, `is_configured_for_uart_tx`, `is_configured_for_uart_rx`, `supports_i2c_sda`, `supports_i2c_scl`, `supports_spi_mosi`, `supports_spi_miso`, `supports_spi_sck`, `supports_spi_cs`, `supports_uart_tx`, `supports_uart_rx` |
| `source_net` | `subcircuit_connectivity_map_key`, `is_power`, `is_ground`, `is_digital_signal`, `is_analog_signal`, `is_positive_voltage_source`, `trace_width`, `min_trace_clearance` |
| `source_trace` | `subcircuit_connectivity_map_key`, `display_name`, `max_length`, `max_via_count`, `min_trace_thickness` |
| `copperline_unit_mapping`, `copperline_pin_numbers` | none |
| Entry in `units` | none |

These ignored fields can carry design intent that the importer **does not check**:

- Pin attributes, for example `do_not_connect`, `must_be_connected`, `requires_power` and `provides_ground`, and net attributes such as `is_power` and `is_ground`. A successful import does not show that a design obeys them.
- `pin_count` and `pin_variant`. The importer does not compare them with the `source_port` records.
- `are_pins_interchangeable`. The importer keeps the given pin numbers and does not swap pins.
- `ftype`. The importer does not give a component a behaviour. For example, an `interconnect` or `simple_ground` component does not connect its pins.
- `subcircuit_connectivity_map_key` on a port, net or trace. Only `source_trace` records connect pins in the graph. A key can contradict those connections, and the importer does not report it.
- `is_subcircuit`. See [Subcircuit ownership](#subcircuit-ownership).

One field is accepted only when it states nothing. `internally_connected_source_port_ids` on a `source_component` lists ports that the part connects internally. The graph cannot express that connection. An empty array is ignored. Each other value, which includes `null`, `[[]]` and a list with one port, returns `unsupported_construct`. The separate record type `source_component_internal_connection` is also outside the accepted table and returns `unsupported_construct`.

The type `SourcePort` also has `source_group_id`, which can state another owner for the port. The subset takes the group from the component, so this field on a `source_port` returns `malformed_field`.

### Record classification

Records with a decoded `type` equal to `source_board` or starting with `pcb_` or `schematic_` are ignored as non-electrical data. Classification uses the decoded string independently of field token, ASCII and capacity checks. An ignored `type` can contain spaces, non-ASCII text, escaped controls or an overlong suffix and is still ignored. `source_board` matches only the exact string; suffixed lookalikes such as `source_board_extra` are not ignored. JSON syntax and global document limits are still validated.

Builder errors are checked first for all records: a decoded `type` that contains the ASCII substring `error` or a record with an `error_type` field is rejected with reason `builder_error`, including under an ignored prefix or after the type storage capacity. Detection uses the decoded string and does not depend on raw UTF-8, `\uXXXX` escapes or escaped controls; a non-ASCII or control character interrupts the substring. For example, `source_error\u00e9`, raw UTF-8 for U+00E9, `source_error\u0000` and `source\u0000error` all return `builder_error`. Invalid JSON syntax, invalid UTF-8 and raw control bytes in strings still return `invalid_json`.

Except for builder errors, ignored records ignore field-level checks: unlisted fields, duplicate known fields, wrong JSON types, invalid tokens, field capacity overflows and mapping limits do not reject an ignored record, and it retains no fields. A record with duplicate `type` fields whose decoded types resolve to different classifications returns `malformed_field` unless a builder error applies; repeated `type` fields that both classify as ignored remain ignored. A nonempty string `type` that is neither accepted nor ignored returns `unsupported_construct`, even when its token, ASCII or capacity checks fail. That check runs after builder errors, JSON syntax checks and global limits, and before field-level errors.

### Unsupported electrical constructs

The subset rejects these constructs without emitting a graph:

- a `source_trace` with zero or multiple entries in either connection array;
- a `source_net` with nonempty `member_source_group_ids`;
- any electrical record type outside the accepted table;
- a field that is not used and not listed in [Part numbers and values](#part-numbers-and-values) or [Ignored fields](#ignored-fields), in an accepted record, a `units` entry or a `numbers` entry;
- an `internally_connected_source_port_ids` value other than an empty array;
- a subcircuit ID that the group hierarchy cannot resolve (see [Subcircuit ownership](#subcircuit-ownership));
- more than one trace for a port;
- more than one port with the same `pin_number` on a component;
- a text in `pin_number`, for example `"A1"`. Use a [`copperline_pin_numbers`](#physical-pin-numbers) record.

A `source_trace` that omits a required connection array returns `malformed_field`. A connection that references an unknown port or net returns `missing_port` or `missing_net`.

### Explicit unit mapping

Circuit JSON does not express graphical units. A component with `unit_count` greater than 1 requires exactly one `copperline_unit_mapping` record for its `source_component_id`. A component with `unit_count` equal to 1 can have no mapping or one mapping with unit 1.

Each mapping record has this shape:

```json
{
  "type": "copperline_unit_mapping",
  "source_component_id": "c_u1",
  "units": [
    { "unit": 1, "pins": [1, 2, 3] },
    { "unit": 2, "pins": [5, 6, 7] },
    { "unit": 3, "pins": [4, 8] }
  ]
}
```

The `units` array must not be empty. Each entry needs a unique `unit` integer and a nonempty `pins` array of physical pin numbers. Unit numbers must cover 1 through `unit_count` exactly once. Every physical pin of the component must appear exactly once. A duplicate mapping record for one component returns `duplicate_identity`. A missing mapping, an empty `units` array (all required units are absent), a missing unit or a missing pin returns `missing_unit_mapping`. A duplicate pin, duplicate unit, out-of-range unit or unknown pin returns `ambiguous_unit_mapping`. Structural errors return `malformed_field` and invalid numeric values return `malformed_number`.

The component remains one physical part in the graph. Only its pins carry a graphical unit number.

### Physical pin numbers

The source format permits only a number in `source_port.pin_number` (`circuit-json` 0.0.574). A ball or a contact such as `A1` has no typed field. A builder can write it in `port_hints` or `name`, but these fields are labels with no rules, so the importer does not use them. A text in `pin_number` is not valid Circuit JSON and returns `malformed_field`.

A `copperline_pin_numbers` record states the physical number of each pin:

```json
{
  "type": "copperline_pin_numbers",
  "source_component_id": "c_u1",
  "numbers": [
    { "pin_number": 1, "number": "A1" },
    { "pin_number": 2, "number": "A2" },
    { "pin_number": 3, "number": "A10" }
  ]
}
```

- `pin_number` selects the port of the component. `number` is the number in the part record, in the KiCad symbol and on the footprint.
- `number` has 1 to 15 printable ASCII characters. A space, `"`, `,`, `[` and `]` are refused, because KiCad uses them for lists of pins. The part record has the same rule. Upper case and lower case are different.
- The record must name each pin of the component one time. A pin without a number returns `missing_pin_number`. A repeated pin, or a pin that the component does not have, returns `ambiguous_pin_number`.
- Two pins with the same `number` return `ambiguous_port`. A second record for the component returns `duplicate_identity`.
- Without this record, the physical number is the decimal text of `pin_number`.
- `copperline_unit_mapping` always uses `pin_number`.

Other readers of Circuit JSON do not know this record. The other records do not change.

## Normalized connectivity graph

The graph is keyed by stable identity, not by display references:

- component key: `(instance_path, source_component_id)`;
- pin key: `(instance_path, source_component_id, pin_number)`;
- net key: `name`, with `source_net_id` as the stable net identity.

`instance_path` is the containing group path, for example `/`, `/LEFT` or `/LEFT/INNER`. A group path starts with `/`. Each nested group adds `/` and its name. The path capacity is 511 bytes plus the null terminator (512 bytes total, `CP_CIRCUIT_INSTANCE_CAP = 512`). A longer group path returns `limit_exceeded`. `display_reference` is only a label. Two components can share a display reference, for example `/LEFT` `R1` and `/RIGHT` `R1`.

The normalized arrays have this deterministic order:

1. `components` sorted by `(instance_path, source_component_id)` using byte order.
2. `pins` sorted by component and then by the physical number. Groups of digits compare as numbers, so `2` is before `10` and `A2` is before `A10`. Without a `copperline_pin_numbers` record, this is the order of `pin_number`.
3. `nets` sorted by `(name, source_net_id)` using byte order.
4. `net_pins` grouped by net order; each net contains its connected pins in pin order. `net.pin_start` and `net.pin_count` select its slice. Open pins have `net_index = -1` and are not in any net slice.

The same records in any order, including different field order, give identical normalized components, pins, nets, net pins and unit assignments. A failed import always leaves an empty graph (`component_count`, `pin_count`, `net_count` and `net_pin_count` are zero). It never emits a partial graph.

## Errors

Rejections use `CpError` with status `CP_STATUS_INPUT`, category `invalid_input`, a stable reason, a message and a nonempty recovery text. The graph is empty after every rejection. The first error fails the import.

### Validation precedence

Checks run in this order. The first failure sets the error. The decoded `type` is classified independently of token, ASCII and type-capacity checks:

1. JSON syntax, valid UTF-8, raw control rejection and global document limits (input size, record count, nesting depth, token budget).
2. Builder error: any record with an `error_type` field or a decoded `type` that contains the ASCII substring `error`.
3. A record with duplicate `type` fields whose decoded types resolve to different classifications returns `malformed_field`.
4. If the record has a missing, empty or non-string `type`: return the first recorded field error when one exists, otherwise `malformed_record`.
5. Ignored record types are skipped. Unknown nonempty string record types return `unsupported_construct`.
6. For accepted record types, an unlisted field in the record, in a `units` entry or in a `numbers` entry, or an `internally_connected_source_port_ids` value other than an empty array, returns `unsupported_construct`.
7. A known field that is not valid for the record type returns `malformed_field`.
8. Recorded field errors for known fields: wrong JSON types, invalid tokens, duplicate known fields, malformed numbers and field limit overflows.
9. Missing required fields and record commit checks: empty or `null` required group identity, a subcircuit ID without a group reference in the same record, duplicate identities, record counts, unsupported trace or net shapes and unit mapping validation.
10. Graph build checks: hierarchy paths, subcircuit ownership, missing references, ports, unit mapping coverage, physical pin numbers and trace resolution.

| Reason | Meaning |
| --- | --- |
| `invalid_argument` | The importer did not receive graph or workspace storage. |
| `invalid_json` | Malformed JSON, invalid UTF-8 in a string, an invalid Unicode escape or unpaired surrogate, a raw control byte in a string, trailing data or broken number/literal syntax. |
| `invalid_root` | The root value is not a JSON array. |
| `malformed_record` | A top-level array element is not an object, a record lacks `type`, or a scalar appears where a record is required. |
| `malformed_field` | A required field is missing or `null`, a field has the wrong JSON type, a known field is duplicated, duplicate `type` fields conflict, a known field is not valid for the record type, a token is invalid or a mapping entry is structurally incomplete. |
| `malformed_number` | An integer field is negative, fractional, in exponent form, overflows or is outside its documented range. |
| `duplicate_identity` | Duplicate group ID, component ID, port ID, net ID, net name, trace ID, unit mapping owner or `copperline_pin_numbers` owner. |
| `ambiguous_group` | Multiple root groups, two groups that resolve to the same instance path, a stated subcircuit ID that conflicts with the group hierarchy, or two separate groups with the same `subcircuit_id`. |
| `invalid_hierarchy` | A group parent cycle or a chain that does not reach the root group. |
| `missing_group` | A referenced `source_group_id` does not exist. |
| `missing_component` | A component has no records, a port references a missing component, or a mapping references a missing component. |
| `missing_port` | A component has no ports, a trace references a missing port, a component has no pins or a mapping cannot be applied. |
| `missing_net` | A trace references a missing net ID. |
| `ambiguous_port` | A component repeats a `pin_number` or a physical number, or a port is connected by more than one trace. |
| `missing_pin_number` | A `copperline_pin_numbers` record does not name each pin of its component. |
| `ambiguous_pin_number` | A `copperline_pin_numbers` record names a pin twice, or a pin that is not on the component. |
| `missing_unit_mapping` | A multi-unit component has no mapping, a mapping has an empty `units` array, or the mapping misses a unit or physical pin. |
| `ambiguous_unit_mapping` | A mapping repeats a pin or unit, uses an out-of-range unit or references a pin outside the component. Empty `units` arrays use `missing_unit_mapping`. |
| `unsupported_construct` | An unsupported record type (including an unknown nonempty string `type` with invalid-token, non-ASCII or overlong text), trace connection shape, nonempty net group scoping, an unlisted field, a stated internal connection, or a stated subcircuit ID that the group hierarchy cannot resolve. |
| `builder_error` | A builder error record, a decoded `type` that contains `error`, or an `error_type` field is present. |
| `limit_exceeded` | A documented size, count, depth, token, path or storage budget is exceeded. |

## Limits

| Budget | Value |
| --- | ---: |
| Input document | 1 MiB (`CP_CIRCUIT_MAX_BYTES = 1048576` bytes) |
| Records | 4096 |
| JSON nesting | 32 levels (`CP_MAX_JSON_DEPTH`) |
| JSON parser steps | 262144 (`CP_MAX_TOKENS`) |
| Source groups | 128 |
| Group hierarchy depth | 32 |
| Components | 512 |
| Ports and physical pins | 2048 |
| Nets | 512 |
| Traces | 2048 |
| Unit mapping entries | 2048 |
| Units per component | 32 |
| `pin_number` | 1 to 9999 |
| Entries of all `copperline_pin_numbers` records | 2048 |
| Physical `number` | 15 characters |
| Identifier field capacity | 64 bytes including the null byte (63 characters) |
| Name capacity | 128 bytes including the null byte (127 characters) |
| Type storage capacity | 128 bytes including the null byte (127 stored characters); classification uses the decoded text without this cap |
| Instance path capacity | 512 bytes including the null byte (511 characters) |

Numeric value range errors return `malformed_number`. Input size, record count, nesting, token, inventory, hierarchy depth, instance path capacity and accepted-record identifier, name and array-element capacity overflow return `limit_exceeded`. Checks fail closed at the boundary. Ignored non-electrical records are checked only for JSON syntax, global document limits and builder errors. They retain no fields, so unlisted fields, duplicate known fields, wrong JSON types, invalid tokens, field capacity overflows and mapping limits do not reject them. Type storage capacity does not reject input: ignored overlong types are ignored and overlong unknown nonempty string types return `unsupported_construct`.

## Offline inspection and report

`engine/src/circuit_inspect.h` provides the reusable inspection entry on top of `cp_circuit_import_json`: `cp_circuit_inspect_text` imports one in-memory document and `cp_circuit_inspect_file` reads one bounded local file through the platform adapter before importing it. The file reader accepts at most `CP_CIRCUIT_MAX_BYTES` (1 MiB). It does not parse TSX, use the network or write files.

`CpCircuitInspectRequest` has `path` (required local file path) and optional `root`. When `root` is non-NULL it must be a readable directory that can be listed, the input must resolve inside that canonical root and the opened file handle must also resolve inside it. An unreadable or non-listable root returns `invalid_path` with an empty graph. `CpCircuitInspect` holds fixed workspace, graph, error and input storage. Keep it out of small thread stacks. `cp_circuit_inspect_init` clears graph, error and input state. Separate concurrent inspections need separate storage.

File rejection reasons use `CP_STATUS_INPUT`, category `invalid_input`, a message and non-empty recovery text. Every rejection leaves the graph empty. The first failure sets the reason: an input over the read budget stays `limit_exceeded` when its close also fails:

| Reason | Meaning |
| --- | --- |
| `invalid_argument` | The request or its input path is NULL. A NULL `CpCircuitInspect` pointer returns `false` without error storage. |
| `invalid_path` | The path is empty, too long or not printable ASCII; or the optional root is not a readable directory. |
| `missing_input` | The input path does not exist. |
| `unreadable_input` | The input is not a regular file, cannot be opened, read or closed cleanly, or its canonical path cannot be resolved. |
| `path_escape` | The canonical input path resolves outside the requested root. |
| `limit_exceeded` | The input file exceeds the 1 MiB read budget, or the importer rejects a documented document limit. |
| `invalid_json`, `malformed_field`, `duplicate_identity`, ... | Importer document content errors keep the reasons documented above. |

### CLI

`copperline inspect --circuit-json <file>` performs this offline inspection through the installed CLI. It reads one bounded local file, writes one compact report to standard output and writes no progress text to standard error. It does not require KiCad, start a subprocess, use the network, open a board file or write project, input or temporary files. The option is exclusive with a project path, `--part` and `--net`; the existing `copperline inspect <project-dir-or-file> [--part REF] [--net NAME]`, `--help` and `--version` forms remain. `--help` lists both inspect forms.

Exit codes follow the inspection CLI convention: `0` success, `2` invalid input (usage, missing or unreadable file, invalid or over-limit content) with an `ok:false` error report and no graph, and `1` for an output write failure or invalid report state. Circuit JSON file and content rejections use schema `copperline.circuit-json.v1`, operation `inspect_circuit_json` and error `code` 2. Argument usage errors keep the existing `copperline.inspect.v1` usage error report with `operation` `inspect`.

### Machine-readable report

`cp_circuit_report_write` writes one compact JSON document and a final newline to the caller's `FILE *`. It returns `false` for a NULL argument, invalid graph links or any output write failure. An abbreviated success document has this shape:

```text
{"schema":"copperline.circuit-json.v1","ok":true,"operation":"inspect_circuit_json","graph":{...},"summary":"Circuit JSON: 5 components, 16 pins, 6 nets, 16 connected pins."}
```

`graph` contains `component_count`, `pin_count`, `net_count`, `connected_pin_count`, and these deterministic arrays:

| Array | Object fields | Order |
| --- | --- | --- |
| `components` | `instance_path`, `source_component_id`, `display_reference`, `unit_count` | `(instance_path, source_component_id)` in byte order |
| `pins` | `instance_path`, `source_component_id`, `pin_number`, `source_port_id`, `unit`, `net` | component order, then the physical number |
| `nets` | `source_net_id`, `name`, `pins` | `(name, source_net_id)` in byte order; each `pins` entry is an object with `instance_path`, `source_component_id` and `pin_number` in pin order |

For a component with a `copperline_pin_numbers` record, each pin in `pins` and `nets[].pins` also has `number`, the physical number. Without the record there is no `number`, and the report has the same bytes as before.

`pins[].net` is the connected net name or `null` for an open pin. `components[].unit_count` and `pins[].unit` carry the validated physical-unit mapping. The serialized graph depends only on the normalized graph, not record order, field order or input file size: reordered fixtures produce byte-identical reports. The summary line has the fixed form `Circuit JSON: <components> components, <pins> pins, <nets> nets, <connected pins> connected pins.`

Error reports have `ok: false`, `operation` `inspect_circuit_json` and an `error` object with `category`, `code`, `reason`, `message` and `recovery`. They omit `graph` entirely so no partial graph is emitted. Report strings are JSON-escaped, in the same way as in [each report](inspect-cli.md#texts).

## Public C API

The public headers are `engine/src/circuit.h`, `engine/src/circuit_inspect.h` and `engine/src/circuit_report.h`. The caller owns one `CpCircuitGraph`, one `CpCircuitWorkspace` and one `CpCircuitInspect` in fixed storage. Keep them out of small thread stacks because they contain the fixed graph, parser staging, the bounded decoded type scratch, input and report state. The importer and inspection operation have no hidden allocation and no cross-call global state. Separate callers need separate storage.

```c
void cp_circuit_graph_init(CpCircuitGraph *graph);
void cp_circuit_workspace_init(CpCircuitWorkspace *workspace);
bool cp_circuit_import_json(const char *text, size_t len,
                            CpCircuitWorkspace *workspace,
                            CpCircuitGraph *graph, CpError *error);

int cp_circuit_find_component(const CpCircuitGraph *graph,
                              const char *instance_path,
                              const char *component_id);
int cp_circuit_find_component_id(const CpCircuitGraph *graph,
                                 const char *component_id);
int cp_circuit_find_pin(const CpCircuitGraph *graph,
                        const char *instance_path,
                        const char *component_id,
                        unsigned pin_number);
int cp_circuit_find_port(const CpCircuitGraph *graph,
                         const char *source_port_id);
int cp_circuit_find_net(const CpCircuitGraph *graph, const char *name);
int cp_circuit_net_pin(const CpCircuitGraph *graph, size_t net_index,
                       size_t position);
```

`cp_circuit_import_json` takes a pointer and a byte length; the buffer need not be null-terminated. On success it clears `error` and fills the complete graph. On failure it clears the graph to zero counts, sets `error` and returns `false`. A NULL `error` pointer is allowed; error details are then not stored. A NULL `workspace` or `graph` returns `false` with reason `invalid_argument`; a non-NULL graph is left empty. A NULL `text` or zero `len` returns `invalid_json`. `cp_circuit_graph_init` and `cp_circuit_workspace_init` do nothing for a NULL pointer. Find functions return the array index or `-1`, and return `-1` for a NULL graph or NULL lookup argument. `cp_circuit_net_pin` returns the pin index or `-1`, and returns `-1` for a NULL graph or an out-of-range net or position.

Inspection and report entry points:

```c
void cp_circuit_inspect_init(CpCircuitInspect *inspect);
bool cp_circuit_inspect_text(const char *text, size_t len,
                             CpCircuitInspect *inspect);
bool cp_circuit_inspect_file(const CpCircuitInspectRequest *request,
                             CpCircuitInspect *inspect);
bool cp_circuit_report_write(const CpCircuitInspect *inspect, FILE *out);
```

`cp_circuit_inspect_text` initializes the result, then imports within the documented limits. `cp_circuit_inspect_file` initializes the result, reads the bounded file and imports it. Both clear the graph on failure. `cp_circuit_report_write` writes an error document when `inspect->error.status` is not `CP_STATUS_OK`, otherwise a success document from the graph; it validates graph link ranges before writing and returns `false` without output when the graph is inconsistent.

The graph structures are:

- `CpCircuitComponent`: `source_component_id`, `instance_path`, `display_reference`, `unit_count`, `stated_numbers`.
- `CpCircuitPin`: `source_port_id`, `pin_number`, `number`, `unit`, `component_index`, `net_index`.
- `CpCircuitNet`: `source_net_id`, `name`, `pin_start`, `pin_count`.
- `CpCircuitGraph`: sorted component, pin and net arrays plus `net_pins` slice storage.

## Fixtures and independent oracle

`fixtures/circuit-json/` contains redistributable cases:

| File | Use |
| --- | --- |
| `dual-follower.json` | Two repeated divider instances with local references `R1` and `R2`, one multi-unit `U1`, ignored PCB/schematic/board records and permitted ignored fields. |
| `dual-follower-reordered.json` | Same records in reversed and reordered sequence, including some reversed field order. |
| `dual-follower-right-r2-pin1.json` | Same as the base fixture with only `RIGHT/R2` pin 1 moved from `BIAS_B` to `BIAS_A`. |

`grid-numbers.json` has two USB connectors with the physical numbers `A1` to `B12` and `SH`. The schematic tests use it.

The expected graph in `engine/tests/test_circuit_json.c` is hard-coded from the reviewed design, not generated from the fixture. The base fixture has five components, sixteen pins, six nets and these connected pin sets in canonical pin order:

| Net | Connected pins in canonical order |
| --- | --- |
| `BIAS_A` | `/ c_u1 pin 3`, `/LEFT c_left_r1 pin 2`, `/LEFT c_left_r2 pin 1` |
| `BIAS_B` | `/ c_u1 pin 5`, `/RIGHT c_right_r1 pin 2`, `/RIGHT c_right_r2 pin 1` |
| `GND` | `/ c_u1 pin 4`, `/LEFT c_left_r2 pin 2`, `/RIGHT c_right_r2 pin 2` |
| `OUT_A` | `/ c_u1 pin 1`, `/ c_u1 pin 2` |
| `OUT_B` | `/ c_u1 pin 6`, `/ c_u1 pin 7` |
| `V5` | `/ c_u1 pin 8`, `/LEFT c_left_r1 pin 1`, `/RIGHT c_right_r1 pin 1` |

`U1` has unit 1 on pins 1, 2, 3; unit 2 on pins 5, 6, 7; and unit 3 on pins 4, 8. The changed fixture differs at only `/RIGHT c_right_r2 pin 1`, which moves from `BIAS_B` to `BIAS_A`. All other pin identities and connections are unchanged.

The focused importer test also covers the type, the limits and the text of each part number and value, open pins, a valid single-unit control, all rejection categories, the complete ignored-field list in each record type, unlisted and near-miss fields, internal connections, subcircuit ownership in both record orders, resource limits at and over boundaries, and clearing a previously populated graph on failure. The inspection test checks the serialized report against an independent hard-coded oracle for the same fixtures, including reordered equality, one changed pin, repeated references, multi-unit mapping, invalid and capacity cases, JSON escaping and output failure.

## Local verification

The importer uses the shared schema-neutral JSON scanner in `engine/src/json_scan.h` for bounded tokenization, UTF-8 and surrogate-pair validation, exact number lexemes and decoded string lengths. The scanner keeps its own fixed token, depth and byte budgets. The standalone importer test compiles without CMake changes. `text.c` uses the host platform adapter to split paths, so the command also compiles that adapter. On Linux:

```sh
gcc -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion \
  -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla -Iengine/src \
  -D_XOPEN_SOURCE=700 -D_GNU_SOURCE -DCOPPERLINE_PLATFORM_LINUX=1 \
  engine/src/circuit_json.c engine/src/circuit_graph.c \
  engine/src/circuit_values.c engine/src/text.c \
  engine/src/json_scan.c engine/src/platform/posix.c \
  engine/src/platform/list_common.c engine/tests/test_circuit_json.c -o test_circuit_json
./test_circuit_json fixtures/circuit-json
```

The inspection test also compiles `engine/src/json_scan.c`, `engine/src/circuit_inspect.c`, `engine/src/circuit_report.c` and the host platform adapter (`engine/src/platform/win32.c` with `-lntdll -ladvapi32` on Windows, or `engine/src/platform/posix.c` plus `engine/src/platform/list_common.c` with the defines from `CMakeLists.txt` on POSIX):

```sh
./test_circuit_inspect fixtures/circuit-json
```

Both tests accept the fixture directory as their first argument and default to `fixtures/circuit-json`.

The bounded fuzz harness `engine/tests/fuzz_parsers.c` includes `json-scan` for the shared scanner and `circuit-json` for the importer. `engine/fuzz/corpus/json-scan/` and `engine/fuzz/corpus/circuit-json/` contain redistributable valid, invalid, type-classification, unit-mapping, field-policy and rejection seeds. `fuzz_replay` replays every seed and an oversized input for both modes; the hosted `engine-fuzz` job runs bounded AFL++ sessions for all twelve modes.

The production CMake target compiles the shared scanner, circuit core, inspection and report writer once in `copperline_core`. CTest registers five mandatory cases:

| Case | Source | Scope |
| --- | --- | --- |
| `json_scan_unit` | `engine/tests/test_json_scan.c` | Shared scanner tokens, escapes, UTF-8 and limits. |
| `circuit_json_focused` | `engine/tests/test_circuit_json.c` | Importer oracle, reordering, changed pin, multi-unit and rejection/limit boundaries. |
| `circuit_json_inspect` | `engine/tests/test_circuit_inspect.c` | File inspection, serialized report oracle, escaping, capacity, NULL and output failures. |
| `circuit_builder_contract` | `engine/tests/case_builder_contract.cmake` | Both circuit units share `circuit_internal.h`; missing-prototype and forced-header compile checks plus a real caller link reject cross-unit declaration mismatches. |
| `installed_circuit_json` | `engine/tests/case_circuit_json.cmake` | Installed `copperline inspect --circuit-json <file>` graph oracle, reordering, changed pin, multi-unit, invalid input/limits, no partial graph, byte preservation, deterministic output and error exits. |

## Integration status and remaining work

The serialized integration chunk wires the shared files. `engine/src/json_scan.c`, `circuit_json.c`, `circuit_graph.c`, `circuit_inspect.c` and `circuit_report.c` are compiled once in `copperline_core`. The scanner files match ticket #6 commit `04623f82a43721c8c175c5810d767c4fba8821ae`. `engine/src/main.c` exposes `copperline inspect --circuit-json <file>`. CTest, production evidence, mandatory case lists, Windows MSVC and portable jobs include the new cases, and `docs/agents/regression-properties.md` records each prior defect and the new properties.

Remaining work outside this ticket chunk:

1. Ticket #24 added the MCP operation. It calls `cp_circuit_inspect_file` with the server root.
2. The hosted `engine-fuzz` and `engine-coverage` jobs passed at `8758c9b`, with the `json-scan` and `circuit-json` modes. A later candidate revision needs its own hosted runs.
3. The recorded coverage snapshot in `engine/coverage-baseline.json` was measured at `0f8ce50` in a local Ubuntu 24.04 container with Clang and LLVM 18.1.3, as root. It covers all 16 owned sources, but it is not a hosted export. The hosted `engine-coverage` job must still pass on the candidate revision. Do not change the reviewed thresholds.
4. Keep `engine/src/json_parse.c` unchanged for project and profile facts until a separate reviewed migration replaces its callers. Circuit JSON consumes the shared token scanner in `engine/src/json_scan.*`; it keeps schema rules, graph mapping and error precedence in `circuit_json.c` and reuses the existing `text`, `status`, `cp_limits` and `CpError` contracts.

Local results from this chunk do not replace hosted GitHub checks or human review.
