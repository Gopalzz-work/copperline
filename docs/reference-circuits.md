# Reference circuits

`copperline check reference` checks the instances of a reviewed reference circuit. It is read-only and offline. It needs no KiCad installation.

**The result is evidence for a reviewer. It is not an approval, and `design_verified` is always `false`.**

```sh
copperline check reference <circuit.json>
copperline check reference <design.json>
copperline check reference <design.json> --reviewed <binding.json>
copperline check reference <design.json> --circuit-json
```

There are two files:

- The **circuit file** has the schema `copperline.reference-circuit.v1`. It holds the pattern, its evidence and its review. It has no data of an instance.
- The **design file** has the schema `copperline.reference-design.v1`. It holds the instances: operating conditions, selected parts and nets. It has no evidence of the pattern.

See [the example](../reference-circuits/adjustable-linear-regulator/README.md): one regulator circuit with a 5 V and a 3.3 V instance.

## Exit status

| Exit | Meaning |
| ---: | --- |
| 0 | The check has no blocker. For a circuit file, the review is current. |
| 1 | Internal or output error |
| 2 | The command line or a file is not valid. The check did not run. |
| 3 | The check has blockers. |
| 4 | `--circuit-json` cannot state a pin number such as `A1`. Use the report. |

## Circuit file

| Member | Content |
| --- | --- |
| `schema`, `id`, `title`, `revision`, `function` | The identity and the function of the circuit |
| `sources` | `id`, `title`, `revision`, `locator` and `sha256` of each document. `sha256` is `null` if the content is not fixed. |
| `ports` | `id` and `meaning`. Each instance connects each port to a net of the design. |
| `nets` | `id` and `meaning`. An internal net. |
| `parts` | `id`, `meaning`, `mandatory`, `unit` (for a part with a value), the accepted parts and `pins` |
| `parameters` | The allowed range of an operating condition: `id`, `meaning`, `unit`, `min` and `max`. `part` is optional. |
| `constants` | A number of the evidence: `id`, `meaning`, `unit`, and `value` or `min` and `max`. `part` is optional. |
| `calculations` | One operation: `id`, `meaning`, `unit`, `op` (`add`, `subtract`, `multiply` or `divide`), `a` and `b` |
| `limits` | `id`, `meaning`, `value`, `unit`, and `min`, `max` or both. `part` is optional. |
| `placement` | An obligation for the board: `id`, `meaning` and `parts` |
| `verification` | A test: `id`, `meaning`, `method` (`calculation`, `simulation`, `bench`, `inspection` or `review`), `required_at` (`schematic` or `production`) and `covers` |
| `review` | Optional. See [Review of a circuit](#review-of-a-circuit). |

- An element cites each document of `sources`.
- `nets`, `constants` and `calculations` can be empty or omitted. Each other array has at least one entry.
- Each part, parameter, constant, calculation, limit and placement obligation cites its evidence with `source` and `place`. `place` is the page, table, figure or equation.
- Each part states which parts its evidence covers. `orderable_ids` with `manufacturer` names exact parts. `symbols` names generic KiCad symbols, for example `Device:R`, and accepts each part record that has one of them in `symbols.generic`. If a part has both, the record must obey both.
- `part` of a parameter, a constant or a limit names the part whose evidence gives the number. A change of this part then opens the item for a review.
- Each entry of `pins` has `number`, `function` and `net`. `net` is a port, an internal net, or `null` for a pin that must stay open.
- All entries share one set of identifiers. An entry can use only the entries before it. Thus a calculation cannot depend on itself.
- `a`, `b` and `value` can name a mandatory part with a value, a parameter, a constant or an earlier calculation.
- A port needs a pin of a mandatory part. An internal net needs two pins, one of them on a mandatory part.
- `covers` of a test names each part, operating condition and result that its text uses. The review list depends on these names. The check cannot compare them with the text.
- An unknown member is always an error.

### Review of a circuit

An engineer reads the circuit and its sources, and then adds `review`. Copy the digest from `circuits[0].digest` of the report.

```json
"review": {
  "reviewer": "R. Example",
  "date": "2026-12-23",
  "statement": "I compared each number and pin with the data sheet.",
  "digest": "fnv1a64:0123456789abcdef"
}
```

The digest covers each member of the file except `review`. After a change it differs, and the review does not apply to the new content:

| `review.status` | Blocker |
| --- | --- |
| `current` | None |
| `unreviewed` | `unreviewed_reference` |
| `stale` | `stale_reference_review` |

The digest finds changes. It is not a signature. Copperline cannot verify who wrote the statement.

## Design file

| Member | Content |
| --- | --- |
| `schema`, `id` | The identity of the design |
| `requirements` | Optional. A [requirements file](requirements.md). |
| `instances` | One entry for each instance |

Each instance has these members:

| Member | Content |
| --- | --- |
| `id` | The name of the instance. It is also the prefix of its internal nets. |
| `circuit` | The circuit file |
| `parameters` | The operating condition for each parameter: `name`, `value` or `min` and `max`, `unit` and its origin |
| `parts` | The selection for each part: `part`, `record`, `value`, `unit` and `tolerance_percent`; or `part`, `fitted: false` and `reason` |
| `connections` | `port` and `net` for each port |
| `edits` | Optional. A local change of one pin: `part`, `pin`, `net` and `reason` |
| `requirements` | Optional. The requirements that the instance must obey: `id`, `calculation`, `conditions` and `verification` |

- File names are relative to the directory of the design file. They cannot leave it.
- The **origin** of a parameter is `requirement` or `source`, not both. `requirement` is the ID of a requirement, and `condition` names one of its operating conditions. Without `condition`, the limits of the requirement are the origin. `source` is a text for a condition that has no requirement.
- The range of a parameter must include each number of its requirement, for all operating points. Each operating point must state the condition.
- `record` is a [part record](part-evidence.md). Each part needs a statement, also an optional one that is not fitted.
- `requirements` compares one calculation with the limits of a requirement. `verification` lists the tests of the circuit that also apply to this requirement. Without `calculation`, `verification` needs an entry. Then the check does not compare the requirement: its state is `not_checked` with the reason `open_item`, and it is not a blocker. Its tests stay open, as all `verification` entries do.
- A comparison applies only to the operating conditions of its requirement. Thus a parameter must cover each condition with a number, for all operating points. A parameter that cites the same requirement and condition covers it. For another parameter, add `conditions` to the entry: `condition` and `parameter`. If the circuit has no parameter for a condition, the instance cannot compare the requirement. Use `verification` only.
- A net name of the design has no space and no `/`. An internal net has the name `<instance>/<net>`, for example `REG1/ADJ`.

### Local edits

An edit moves a pin to another port or internal net of the pattern, or opens it with `null`. It changes only its instance. The review of the circuit does not cover it, so each edit gives the blocker `local_edit`. To use the change, make a new circuit revision and let an engineer review it.

Two instances share only the nets of the design that both name. `shared_nets` lists them. The check does not examine an effect through these nets, for example the total current of a supply.

## Check

The check does these steps for each instance. A step does not stop the others.

1. Compare the review with the content of the circuit file.
2. Compare each parameter with the allowed range and with its requirement.
3. Compare each part record with the part: manufacturer and orderable identifier or generic symbol, complete evidence, and each pin number and function. A pin that only one side has is a blocker.
4. Calculate each value and compare the limits.
5. Compare the operating conditions and the limits of the requirements.

### Numbers

The check uses ranges. The range of a part is its value with the tolerance. Each operation rounds the minimum down and the maximum up, with 18 digits. The report rounds in the same directions to nine digits. The check uses no floating-point numbers.

An input can have an effect on a value in two directions. For example, the resistor `R1` sets the output voltage and also the current of the divider. Then the calculated range can be wider than the real one. The check uses these rules:

- If the range is inside the limits, the limit passes. The real range is also inside.
- If the range is fully outside, the limit fails.
- If only a part is outside and the range can be too wide, the state is `not_checked` with the reason `conservative_bounds`. Make the input ranges smaller, or show the limit with another method.
- If only a part is outside and the range is exact, the limit fails.

The rounding can put a value that is exactly on a limit a very small step outside. Then the check reports a failure or an open item, and never a pass that is not true.

A parameter that is missing, outside its range or does not cover its requirement has no value for the calculations. The dependent results have the state `not_checked` and the reason `missing_input`.

The units are those of [requirements validation](requirements.md), and `1`, `%` and `degC/W`. A calculation with a wrong dimension is an error of the circuit file. `degC` is a temperature or a difference of temperatures. The check does not know which one.

### Blockers

| Code | Meaning |
| --- | --- |
| `unreviewed_reference`, `stale_reference_review` | The circuit has no current review. |
| `local_edit` | The instance differs from the reviewed connections. |
| `missing_parameter`, `out_of_range` | An operating condition is missing or outside the allowed range. |
| `requirement_not_covered` | The operating condition is smaller than its requirement. |
| `condition_not_covered` | No parameter covers this condition of a requirement that the instance compares. The item is `<requirement>.<condition>`. |
| `ambiguous_requirement` | The load mode of the requirement is open. |
| `missing_part`, `part_not_stated`, `missing_value` | A mandatory part is not fitted, or a statement is missing. |
| `part_not_covered` | The evidence of the circuit does not apply to this manufacturer and orderable identifier. |
| `part_kind_differs` | The part record has none of the generic symbols that the circuit accepts. For example, a capacitor is in the place of a resistor. |
| `incomplete_record` | The part record has missing or conflicting evidence. |
| `pin_missing`, `pin_unexpected`, `pin_function_differs`, `no_connect_conflict` | The pins of the record and of the circuit differ. |
| `unconnected_port`, `ports_joined` | A port has no net, or two ports have the same net. |
| `calculation_not_checked` | The divisor can be zero, or a number is too large. |
| `limit_failed`, `limit_not_checked` | A limit of the circuit |
| `requirement_failed`, `requirement_not_checked` | A limit of a requirement |
| `number_range` | A number has too many digits for the check. |
| `stale_review` | The reviewed binding differs. |

`kind` is `failed` for a proved problem and `missing` for an open item. The report stores the first 128 blockers. `blocker_count` counts all of them.

## Report

The report has the schema `copperline.reference-check.v1`. `complete` is `true` when each step has a result, also when a result is a failure. It is `false` if a blocker has the kind `missing`, and for an error.

- `circuits` has the identity, the digest, the review and the sources of each circuit file.
- `instances` has the results. In each entry, `input` is the statement of the instance with its place in the design file, and `reference` is the bound and the evidence of the circuit. Thus each value names its input, and the two are always separate.
- `pins` is the exact pin map: `part`, `number`, `function`, `type`, `net`, `reference_node`, `matched` and `edited`.
- `placement` and `verification` list the open obligations and tests. The check does not close them.
- `requirements_not_compared` lists the requirements of the file that no instance compares with a calculation.
- `not_checked` lists what no result covers.

For an error, `error.reason` names the problem, `error.file` the file and `error.path` the member. `error.file` is `null` for the file on the command line and `reviewed` for the binding.

`--circuit-json` writes the instances as [Circuit JSON](circuit-json.md) with exact physical pins. It has no values and no orderable identifiers. The command writes it only if the check has no blocker. With a blocker, the command writes the report. `copperline inspect --circuit-json` reads the result.

## Changes after a review

A check without blockers has a `binding` with the schema `copperline.reference-binding.v1`. It has one digest for the circuit side and one for the instance side of each item. Save this object in a file. After a change, give it to `--reviewed`:

- `review.status` is `current` or `stale`.
- `review.needs_review` lists each item that needs a new review: `circuit`, `connections`, `parameter`, `constant`, `part`, `port`, `net`, `calculation`, `limit`, `placement`, `requirement` and `verification`.
- `change` is `changed`, `added` or `removed` for an item with a new content, and `affected` for an item that depends on one. `causes` names the changed items. `origin` is `reference` for a change of the circuit file and `instance` for a change of the design, a requirement or a part record.
- `added_instances` and `removed_instances` list the instances that only one side has.

For example, another value of `R2` in one instance affects the calculated output voltage, its limits, its requirement and its bench test. It does not affect the output current, the input capacitor or the other instance.

`connections:pins` is the set of all pins with their nets, the fitted parts and the local edits. The order of the parts in the circuit file is also in it. A change of this set can change each result. Thus it opens all parameters, calculations and tests of the instance, and the limits and requirements that depend on them. `circuit` is the text at the head of the circuit file, for example its revision. A change of this text alone opens no other item.

Another net of a port can bring another supply or load. Thus it opens all parameters of the instance and the items that depend on them. A requirement also depends on its tests: a changed test, or a changed item that the test covers, opens it.

A changed requirement opens each parameter that cites it, also if the number of its condition is the same. A new version of the rules changes `checker`, and then the review is stale. The order of the instances in the file has no effect.

A changed or damaged binding gives `digest_mismatch`. The binding is not a signature and not an approval.

## Not checked

- The identity and the competence of the reviewer, and the content of the cited documents.
- The part records against the installed KiCad libraries. Use [`check part`](part-evidence.md).
- The value and the tolerance of an instance against its part record. A record has no field for the value. Thus the check accepts the record of a 240 ohm resistor for a value of 720 ohm.
- The load mode of an operating point. The check compares only conditions with a number.
- The ratings in the part records against the calculated values.
- Effects between instances on shared nets.
- Placement, routing, simulation and measurements.

The command is not a tool of the [MCP server](mcp-server.md) yet.

## Budgets

| Item | Limit |
| --- | ---: |
| Size of one file | 262144 bytes |
| Size of the requirements file | 131072 bytes |
| Instances, and circuit files of one design | 8 |
| Ports, nets, parts | 12, 24, 24 |
| Pins of one circuit, of one part | 128, 64 |
| Parameters, constants | 16, 16 |
| Calculations, limits | 32, 32 |
| Placement obligations, verification cases | 16, 16 |
| Sources | 8 |
| Orderable identifiers and symbols of one circuit | 64 |
| Edits, requirements of one instance | 16, 16 |

A larger file gives `limit_exceeded`.

## Tests

| Test | Content |
| --- | --- |
| `unit_reference` | Interval arithmetic with whole numbers as the oracle, units, digests and one error for each rule of the files |
| `installed_reference` | Two instances with values, pins and Circuit JSON; each blocker; local edits; errors |
| `installed_reference_parts` | A part with three units, exact values, `--circuit-json` with a pin number that it cannot state, and the blockers and errors that the example cannot give |
| `installed_reference_review` | The exact list of open items after a change of a part, a requirement, a circuit and an instance |
| `fuzz_replay` | The modes `reference-design` and `reference-binding` |
