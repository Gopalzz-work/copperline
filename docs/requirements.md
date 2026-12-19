# Requirements validation

This document defines the typed engineering requirements model, its validation rules, the public C11 API and the JSON schema for `requirements.json`.
The typed model is separate from connectivity.
It is also separate from the design brief, but it keeps links to brief source clauses.

**Status.** The typed validation core, the shared bounded JSON scanner, the requirements JSON loader and the requirements check operation with machine-readable reporting are implemented in new `requirements*` and `json_scan.*` files.
Standalone tests cover the typed core, the scanner, malformed input, decimal boundaries, both delivered fixtures through the C API and the operation report.
CLI commands, build wiring and hosted evidence are not implemented in this slice.
Section [Integration boundary](#integration-boundary) lists the open items.

## Design rules

- Read natural-language interpretation outside the engine. The agent supplies structured requirements.
- Keep the original brief and link each requirement to one or more source clauses.
- Report missing information by requirement ID. Do not invent an engineering limit.
- Reject duplicate IDs, incompatible units, contradictory ranges and invalid fields.
- Keep nominal, worst-case and transient operating points independent. A pass at one point does not satisfy another point.
- Distinguish missing information from a measured failure. Missing information gives `NOT CHECKED`. A measured value outside a limit gives `FAIL`.
- Do not let one case hide a failure in another case.
- Ask a clear question for an ambiguous peak or continuous load. Accept one recorded resolution and keep the original brief link.

## Typed model

Each requirement is a `CpRequirement` value. The caller initializes it with `cp_requirement_init`.

| Field | Type | Rule |
| --- | --- | --- |
| `id` | `char[32]` | Stable ID. One or more characters from `A-Z`, `a-z`, `0-9`, `.`, `_` or `-`. Must be unique in a set. |
| `sources` | `CpSourceClause[4]` | One or more brief citations. |
| `source_count` | `size_t` | Number of used source entries. |
| `subject` | `char[48]` | Nonempty printable subject, such as `+5V`. |
| `measurement` | `CpMeasurement` | Supported measured quantity. Defines the required unit dimension. |
| `limits` | `CpLimit` | Lower bound, upper bound or both. At least one bound is required. |
| `cases` | `CpOperatingCase[3]` | One or more independent operating points. |
| `case_count` | `size_t` | Number of used operating cases. |
| `verifications` | `CpVerificationMethod[8]` | One or more verification methods and their approval stages. |
| `verification_count` | `size_t` | Number of used verification methods. |
| `mandatory` | `bool` | True when the requirement is mandatory. |

A source clause has a `reference` token, such as `brief#load`, and an optional `excerpt`.
The reference is a stable pointer to a clause in the design brief.
The excerpt keeps the source text visible in derived reports.

A limit has `has_min`, `min`, `has_max` and `max`.
Each bound is a `CpQuantity`. A bound unit must be compatible with the measurement dimension.
When both bounds exist, their canonical values must satisfy `min <= max`.
Equality is permitted. A pair with `min > max` is a contradictory range.
A requirement can have only a lower limit or only an upper limit. The absent side does not constrain the measurement.
When both bounds exist, a measured value equal to either bound passes.
Measurements and limits can use different compatible units, such as 5000 mV against 4.75 V to 5.25 V limits.

### Quantities and units

`CpQuantity` stores `value_micro` and `unit`.
`value_micro` is the value in the stated unit multiplied by `CP_QUANTITY_SCALE` (1,000,000).
The representation uses `int64_t`. It does not use floating point.
Conversion to a canonical integer uses exact powers of 1000. It rejects overflow.

| Dimension | Supported units | Canonical scale unit |
| --- | --- | --- |
| Voltage | `uV`, `mV`, `V`, `kV` | 1e-6 `uV` (1 pV) |
| Current | `uA`, `mA`, `A` | 1e-6 `uA` (1 pA) |
| Temperature | `degC` | 1e-6 `degC` |
| Power | `uW`, `mW`, `W`, `kW` | 1e-6 `uW` |
| Resistance | `uohm`, `mohm`, `ohm`, `kohm`, `Mohm` | 1e-6 `uohm` |
| Capacitance | `pF`, `nF`, `uF`, `mF`, `F` | 1e-6 `pF` |
| Inductance | `uH`, `mH`, `H` | 1e-6 `uH` |
| Frequency | `Hz`, `kHz`, `MHz` | 1e-6 `Hz` |
| Time | `ns`, `us`, `ms`, `s` | 1e-6 `ns` |

`CpUnit` also has `CP_UNIT_NONE` for an unset value. `CP_UNIT_NONE` and values outside the table are unknown units.
Temperature conversion does not translate to Kelvin. This model compares temperatures in `degC` only.
A future input parser must convert JSON decimal numbers to exact `value_micro` values.
Reject a number that needs more than six fractional digits of its stated unit or that overflows `int64_t`.

`cp_quantity_compare` accepts only two quantities with the same dimension.
For compatible quantities it sets `order` to `-1`, `0` or `1` and returns `true`.
For incompatible dimensions, unknown units, overflow or null arguments it returns `false` and does not change `order`.
For example, 5 V versus 5 A is rejected, while 4750 mV and 4.75 V compare equal.

### Measurement names

| `CpMeasurement` | Name | Dimension |
| --- | --- | --- |
| `CP_MEASUREMENT_VOLTAGE` | `voltage` | Voltage |
| `CP_MEASUREMENT_STEADY_STATE_VOLTAGE` | `steady_state_voltage` | Voltage |
| `CP_MEASUREMENT_VOLTAGE_DROP` | `voltage_drop` | Voltage |
| `CP_MEASUREMENT_CURRENT` | `current` | Current |
| `CP_MEASUREMENT_POWER` | `power` | Power |
| `CP_MEASUREMENT_TEMPERATURE` | `temperature` | Temperature |
| `CP_MEASUREMENT_RESISTANCE` | `resistance` | Resistance |
| `CP_MEASUREMENT_CAPACITANCE` | `capacitance` | Capacitance |
| `CP_MEASUREMENT_INDUCTANCE` | `inductance` | Inductance |
| `CP_MEASUREMENT_FREQUENCY` | `frequency` | Frequency |
| `CP_MEASUREMENT_TIME` | `time` | Time |

`CP_MEASUREMENT_NONE` means that the measurement is missing.

### Operating points and conditions

Each `CpOperatingCase` has one `point` and one or more `conditions`.
A requirement can have at most one case for each point:

- `CP_OPERATING_NOMINAL` (`nominal`)
- `CP_OPERATING_WORST_CASE` (`worst_case`)
- `CP_OPERATING_TRANSIENT` (`transient`)

A condition has a name, a `kind` and typed data.
Names are printable tokens. Names must be unique within one case.

- `CP_CONDITION_QUANTITY` has `min` and `max` quantities. A single value sets `min` equal to `max`. Both endpoints must have the same dimension, and their canonical values must satisfy `min <= max`.
- `CP_CONDITION_LOAD_MODE` has `load_mode`. The values are `CP_LOAD_MODE_UNSPECIFIED`, `CP_LOAD_MODE_CONTINUOUS` and `CP_LOAD_MODE_PEAK`.

### Verification methods and approval stages

A `CpVerificationMethod` has a `name` token, a `kind` and a `stages` bit mask.
The supported names include methods such as `ngspice:dc-load` and `bench:dc-load`.
Method names must be unique within one requirement.

| `CpVerificationKind` | Meaning |
| --- | --- |
| `CP_VERIFICATION_CALCULATION` | Recorded calculation |
| `CP_VERIFICATION_SIMULATION` | Bounded external simulation |
| `CP_VERIFICATION_BENCH` | Physical bench measurement |
| `CP_VERIFICATION_INSPECTION` | Inspection of files or artifacts |
| `CP_VERIFICATION_REVIEW` | Human or expert review |

`stages` uses these bit values:

- `CP_STAGE_SCHEMATIC` (`1`) for schematic approval.
- `CP_STAGE_PRODUCTION` (`2`) for production approval.

A method must name at least one stage. Bits outside these two stages are invalid.
`cp_requirement_requires_stage` reports if a requirement uses any method at a selected stage.

## Validation

`cp_requirement_validate_one` checks one requirement. `cp_requirement_set_validate` checks a set, including duplicate IDs. `cp_requirement_set_add` validates a requirement, rejects a duplicate ID and adds it only when valid. A rejected item does not change the set.

`CpRequirementReport` stores up to 32 diagnostics. Each diagnostic stores an issue code, the requirement index, the requirement ID and a bounded detail string.
`report.ok` is true only when the report has no diagnostics and is not truncated.
If more than 32 issues occur, `report.truncated` becomes true and `report.ok` becomes false.
`cp_requirement_validate_one` reports `multiple_load_mode` when an operating case has more than one load-mode condition.
It reports `ambiguous_source` when more than one source clause matches any condition name.

| Issue code | Name | Class | Meaning |
| --- | --- | --- | --- |
| `CP_REQ_ISSUE_INVALID_ARGUMENT` | `invalid_argument` | Invalid | A required argument is null. |
| `CP_REQ_ISSUE_MISSING_ID` | `missing_id` | Missing | The ID is empty. |
| `CP_REQ_ISSUE_INVALID_ID` | `invalid_id` | Invalid | The ID has invalid characters or no terminator. |
| `CP_REQ_ISSUE_DUPLICATE_ID` | `duplicate_id` | Invalid | Another requirement in the set has the same ID. |
| `CP_REQ_ISSUE_MISSING_SOURCE` | `missing_source` | Missing | The requirement has no source clause. |
| `CP_REQ_ISSUE_INVALID_SOURCE` | `invalid_source` | Invalid | A source reference has an invalid token, or an excerpt is not printable. |
| `CP_REQ_ISSUE_DUPLICATE_SOURCE` | `duplicate_source` | Invalid | Two source entries cite the same clause. |
| `CP_REQ_ISSUE_AMBIGUOUS_SOURCE` | `ambiguous_source` | Invalid | More than one source clause matches a condition name. |
| `CP_REQ_ISSUE_MISSING_SUBJECT` | `missing_subject` | Missing | The subject is empty. |
| `CP_REQ_ISSUE_INVALID_SUBJECT` | `invalid_subject` | Invalid | The subject is not printable or is not terminated. |
| `CP_REQ_ISSUE_MISSING_MEASUREMENT` | `missing_measurement` | Missing | The measurement is `CP_MEASUREMENT_NONE`. |
| `CP_REQ_ISSUE_INVALID_MEASUREMENT` | `invalid_measurement` | Invalid | The measurement value is outside the enum. |
| `CP_REQ_ISSUE_MISSING_LIMIT` | `missing_limit` | Missing | Neither a lower nor an upper limit exists. |
| `CP_REQ_ISSUE_UNKNOWN_UNIT` | `unknown_unit` | Invalid | The unit is `CP_UNIT_NONE` or unsupported. |
| `CP_REQ_ISSUE_INCOMPATIBLE_UNIT` | `incompatible_unit` | Invalid | Units use different dimensions in one limit or range. |
| `CP_REQ_ISSUE_CONTRADICTORY_RANGE` | `contradictory_range` | Invalid | The lower bound is above the upper bound. |
| `CP_REQ_ISSUE_VALUE_OVERFLOW` | `value_overflow` | Invalid | Canonical scaling exceeds `int64_t`. |
| `CP_REQ_ISSUE_MISSING_CASE` | `missing_case` | Missing | The requirement has no operating case. |
| `CP_REQ_ISSUE_DUPLICATE_CASE` | `duplicate_case` | Invalid | The same operating point appears more than once. |
| `CP_REQ_ISSUE_INVALID_OPERATING_POINT` | `invalid_operating_point` | Invalid | The point value is outside the enum. |
| `CP_REQ_ISSUE_MISSING_CONDITION` | `missing_condition` | Missing | An operating case has no conditions. |
| `CP_REQ_ISSUE_DUPLICATE_CONDITION` | `duplicate_condition` | Invalid | Two conditions in one case have the same name. |
| `CP_REQ_ISSUE_INVALID_CONDITION` | `invalid_condition` | Invalid | A condition name, kind or load mode is invalid. |
| `CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE` | `ambiguous_load_mode` | Missing | A case is ambiguous about continuous or peak load. |
| `CP_REQ_ISSUE_MULTIPLE_LOAD_MODE` | `multiple_load_mode` | Invalid | A case has more than one load-mode condition. |
| `CP_REQ_ISSUE_MISSING_VERIFICATION` | `missing_verification` | Missing | The requirement has no verification method. |
| `CP_REQ_ISSUE_INVALID_VERIFICATION` | `invalid_verification` | Invalid | A verification name or kind is invalid. |
| `CP_REQ_ISSUE_DUPLICATE_VERIFICATION` | `duplicate_verification` | Invalid | Two methods have the same name. |
| `CP_REQ_ISSUE_MISSING_APPROVAL_STAGE` | `missing_approval_stage` | Missing | A method has an empty stage mask. |
| `CP_REQ_ISSUE_INVALID_APPROVAL_STAGE` | `invalid_approval_stage` | Invalid | A method has unknown stage bits. |
| `CP_REQ_ISSUE_TOO_MANY_ITEMS` | `too_many_items` | Invalid | A count field is above its fixed capacity. |
| `CP_REQ_ISSUE_LIMIT_EXCEEDED` | `limit_exceeded` | Invalid | A set or resolution operation exceeds a capacity. |

Resolution operations also use `CP_REQ_ISSUE_INVALID_ARGUMENT`, `CP_REQ_ISSUE_DUPLICATE_CONDITION`, `CP_REQ_ISSUE_LIMIT_EXCEEDED`, `CP_REQ_ISSUE_MULTIPLE_LOAD_MODE`, `CP_REQ_ISSUE_AMBIGUOUS_SOURCE`, `CP_REQ_ISSUE_UNKNOWN_REQUIREMENT`, `CP_REQ_ISSUE_UNKNOWN_CASE`, `CP_REQ_ISSUE_NOT_AMBIGUOUS`, `CP_REQ_ISSUE_INVALID_LOAD_MODE` and `CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE`.

## Evidence evaluation

`cp_requirement_evaluate` takes one requirement and zero or more `CpMeasuredPoint` values.
Each measured point has an operating point and a measured quantity.
The function returns independent per-case results in `CpRequirementResult.cases`.

Each `CpCaseResult` has a `state`, a `reason`, the point, and the supplied measurement.
`CpEvidenceState` uses the specification states:

| State | Name | Meaning |
| --- | --- | --- |
| `CP_EVIDENCE_NOT_CHECKED` | `not_checked` | Evidence is missing, invalid or incomplete. The result is not a failure. |
| `CP_EVIDENCE_PASS` | `pass` | The measurement meets the limits. |
| `CP_EVIDENCE_FAIL` | `fail` | The measurement is outside a limit. |
| `CP_EVIDENCE_NOT_APPLICABLE` | `not_applicable` | Reserved for a case that does not apply. |
| `CP_EVIDENCE_WAIVED` | `waived` | Reserved for a human waiver. This core does not create waivers. |

The evaluation reasons are `none`, `invalid_requirement`, `missing_case`, `missing_condition`, `missing_limit`, `missing_measurement`, `missing_unit`, `incompatible_unit`, `value_overflow`, `below_min`, `above_max`, `duplicate_measurement` and `ambiguous_load_mode`.

The aggregate result obeys these rules in requirement case order:

1. If any required case is `FAIL`, the aggregate is `FAIL` with the first failure reason.
2. Else if any required case is `NOT CHECKED`, the aggregate is `NOT CHECKED` with the first missing reason.
3. Else the aggregate is `PASS`.

A missing measurement for `worst_case` gives `NOT CHECKED`. A measured value above the maximum gives `FAIL`.
A passing `nominal` case never sets another operating point to `PASS`.
Duplicate evidence for the same point gives `NOT CHECKED` with `duplicate_measurement`.
A measured unit must match the measurement dimension. A missing unit gives `missing_unit`.

If validation fails only with untruncated `ambiguous_load_mode` diagnostics, evaluation continues for all cases.
Each ambiguous case gives `NOT CHECKED` with reason `ambiguous_load_mode` and stores no measured value.
Supplied evidence for an ambiguous case is not compared with limits and cannot give `PASS` or `FAIL`.
Resolved cases in the same requirement are evaluated independently, so a failure in a resolved case gives aggregate `FAIL` beside an ambiguous or missing case.
Any other validation diagnostic, a truncated validation report or invalid arguments fail closed with aggregate `NOT CHECKED`, a rejection reason and no case results.

## Ambiguous peak versus continuous load

A quantity condition named `load` with a current dimension is a load current condition.
A case can have at most one load-mode condition.
Validation reports `multiple_load_mode` with the requirement ID when a case has more than one load-mode condition, regardless of condition order or value.
Such a case is invalid and `cp_requirement_case_is_load_ambiguous` returns false.
Otherwise, the case is ambiguous when it has a load current and no resolved `load_mode`, or when its single explicit `load_mode` condition has value `unspecified`.
Validation reports `ambiguous_load_mode` with the requirement ID.
Evaluation reports that case as `NOT CHECKED` with reason `ambiguous_load_mode` and no measured value.
A supplied measurement for an ambiguous case is never evaluated and cannot give `PASS` or `FAIL`.
Other cases in the same requirement remain independent and keep their own state and reason.

`cp_requirement_questions` reports one `CpQuestion` for each ambiguous case.
It returns false and leaves an initialized, empty question list when a case has more than one load-mode condition or when an ambiguous case's condition name matches more than one source clause.
A full list sets `truncated` and returns true.
The question stores the requirement ID, source reference, source excerpt, subject, point, condition name, load values and a bounded prompt.
The question and trace bind the source clause to the condition name.
The selected source reference equals the complete condition name or ends with `#` plus the complete condition name.
The comparison is bounded and includes every character of a condition name, including `#` characters.
For a load current condition the condition name is `load`.
For an explicit load-mode condition with no load current condition, the question and trace use the actual load-mode condition name.
Source clause order does not change the selection.
If more than one source clause matches the same condition name, validation reports `ambiguous_source`.
Questions and resolution reject that ambiguous binding with `ambiguous_source`; they do not select a clause by input order.
The requirement keeps its source clauses in their given order.
If no source clause matches the condition name, the source reference and source excerpt are empty, and the prompt uses the general label `brief`.
For the fixture, the prompt is:

```text
PWR-01 (brief#load): is the 2 A load continuous or peak?
```

`cp_requirement_resolve_load_mode` accepts the resolution:

- The chosen mode must be `continuous` or `peak`. Other values are rejected with `invalid_load_mode`.
- The resolution source must be a nonempty printable token, such as `engineer:review-1`. A missing source is rejected with `missing_resolution_source`.
- The operating point must exist in the requirement. An unknown point is rejected with `unknown_case`.
- A case that is not ambiguous is rejected with `not_ambiguous`.
- A case with more than one load-mode condition is rejected with `multiple_load_mode`.
- If the case already has a load mode condition, the function updates it in place. The trace and question use that condition's actual name.
- Otherwise the function adds one condition named `load_mode` if capacity permits. A full condition list is rejected with `limit_exceeded`.
- If the case has no load mode condition and another condition already uses the name `load_mode`, the function rejects the resolution with `duplicate_condition`.
- A case whose condition name matches more than one source clause is rejected with `ambiguous_source`.
- If the function would add the default `load_mode` condition and that new condition name matches more than one source clause, the function rejects the resolution with `ambiguous_source`.
- A rejected resolution does not change the requirement and does not write a trace.

On success, the function returns a `CpResolutionTrace`.
The trace stores the requirement ID, original brief reference and excerpt, subject, point, condition name, stated load values, chosen mode and resolution source.
The trace uses the same source clause and condition name as the reported question.
The requirement keeps its original source clauses.
The original question and resolution remain traceable to the same brief clause.
A successful resolution of an otherwise valid requirement yields a requirement that passes `cp_requirement_validate_one`.
When another case in the same requirement remains ambiguous, the targeted resolution still succeeds and keeps its trace. The remaining case keeps its question and validation diagnostic and evaluates as `NOT CHECKED` with reason `ambiguous_load_mode`. The resolved case evaluates independently with its bound evidence, so a measured failure there makes the requirement `FAIL` while the other case stays ambiguous. Without such a failure, the remaining `NOT CHECKED` case keeps the aggregate `NOT CHECKED`.

When a serialized trace has both `min` and `max`, both quantities must have the Current dimension.
Their canonical values must satisfy `min <= max`.
Equal bounds are valid.
Compatible scaled current units, such as 1000 mA to 2 A, are valid.
Both bounds can be absent for a case with no load current condition.
An enclosing `unit` must agree with any endpoint object `unit` and requires at least one bound.
A trace that fails these rules fails trace validation with `invalid_resolution`.

## JSON schema

The canonical document has a `schema` field with value `copperline.requirements/1`, an optional `brief` path and a `requirements` array.
Each requirement entry maps to the typed model:

```json
{
  "schema": "copperline.requirements/1",
  "brief": "fixtures/requirements/brief.md",
  "requirements": [
    {
      "id": "PWR-01",
      "sources": [
        {
          "reference": "brief#load",
          "excerpt": "The supply shall deliver 2 A."
        }
      ],
      "subject": "+5V",
      "measurement": "steady_state_voltage",
      "limits": {
        "min": {"value": 4.75, "unit": "V"},
        "max": {"value": 5.25, "unit": "V"}
      },
      "operating_points": [
        {
          "point": "nominal",
          "conditions": [
            {"name": "load", "min": 2, "max": 2, "unit": "A"},
            {"name": "load_mode", "kind": "load_mode", "mode": "continuous"}
          ]
        }
      ],
      "verification": [
        {
          "name": "ngspice:dc-load",
          "kind": "simulation",
          "required_at": ["schematic"]
        }
      ],
      "mandatory": true
    }
  ]
}
```

Schema rules for `cp_requirements_load`:

- The top-level object has a required `schema` string with value `copperline.requirements/1`, an optional `brief` string path, a required `requirements` array and an optional `resolutions` array. Each object rejects unknown fields and duplicate keys after string decoding.
- A requirement entry accepts `id`, `sources`, `subject`, `measurement`, `limits`, `operating_points`, `verification` and optional `mandatory` (default `false`). A source entry accepts `reference` and optional `excerpt` (default empty). Case entries require `point` and accept `conditions`.
- A quantity endpoint is a scalar number or an object with `value` (number) and `unit` (string). A scalar endpoint uses the `unit` field of its enclosing object (`limits`, condition or resolution trace). An enclosing `unit` must have at least one endpoint in the same object and must equal every endpoint object's `unit`; a different unit is a contradiction, even when the dimensions agree. Limits and conditions reject a contradiction or an unused enclosing `unit` with `invalid_value`. Resolution traces reject them with `invalid_resolution`. Limits accept `min`, `max` and optional `unit`; either or both bounds can be present. A condition with no `kind` field or `kind` equal to `quantity` is a quantity condition. A quantity condition uses `min` and `max` with optional `unit`, or a single `value` that sets `min` equal to `max`. A condition with `kind` equal to `load_mode` requires `mode` with value `unspecified`, `continuous` or `peak` and accepts no quantity fields.
- `verification[]` entries require `name`, `kind` and `required_at`. `kind` is `calculation`, `simulation`, `bench`, `inspection` or `review`. `required_at` is an array of stage names: `schematic` or `production`. The parser converts the array to the stage bit mask.
- A `resolutions` array stores `CpResolutionTrace` records with `requirement_id`, `source_reference`, `source_excerpt`, `subject`, `point`, `condition_name`, optional `min` and `max` (both present or both absent), optional `unit`, `resolved_mode` (`continuous` or `peak`) and `resolution_source`. It does not change the original source clauses in `requirements`. When `min` and `max` are present, both use the Current dimension, use compatible units and satisfy `min <= max` after exact canonical conversion. Equal bounds and compatible scaled current units are valid. Both bounds can be absent together. A `unit` with no bounds is invalid. A trace with only one bound, another dimension, incompatible units, a reversed range, an overflowing quantity, a scalar bound without an enclosing `unit` or a conflicting enclosing `unit` fails trace validation with `invalid_resolution`.
- JSON numbers are converted exactly to `value_micro` with integer arithmetic. The parser removes insignificant leading and trailing zeros, applies the decimal exponent, rejects values that need more than six fractional digits of the stated unit and rejects values outside `int64_t`. For example, `4.75` becomes `4750000` and `2500e-3` becomes `2500000`.
- The loader rejects duplicate keys after decoding, invalid UTF-8, lone or reversed surrogate pairs, trailing data, unknown fields, unsupported units and invalid enum values. String fields must fit their fixed capacities and reject embedded NUL bytes.
- After decoding, the loader runs `cp_requirement_set_validate`. It accepts diagnostics of type `ambiguous_load_mode` so an ambiguous document can be questioned and resolved. It rejects all other validation diagnostics, including duplicate IDs, incompatible units, contradictory ranges, missing fields and capacity errors.
- `cp_requirements_load` clears the output document before parsing. On failure, it clears the document again and returns a status. It never leaves partial requirements, resolutions or brief state.

The brief source example in the Phase 1 specification uses a singular `source` string and top-level `conditions`.
This model supports the same facts with `sources` and `operating_points`. The canonical parser accepts only the `sources` and `operating_points` form. A future compatibility adapter can map the singular form to one source and one `nominal` case.

Fixtures:

- [brief](../fixtures/requirements/brief.md)
- [ambiguous requirements](../fixtures/requirements/requirements-ambiguous.json)
- [resolved requirements with three operating points and trace](../fixtures/requirements/requirements-resolved.json)

The standalone fixture check reads both fixture files with the CMake built-in JSON parser and checks the question and trace fields. Run it from the repository root:

```sh
cmake -P engine/tests/test_requirements_fixtures.cmake
```

`engine/tests/test_requirements_json.c` loads both fixtures through `cp_requirements_load` and checks questions, resolution, trace, units, cases, invalid input, limits and cleared output. It also checks trace quantity dimension, ordering and unit rules, enclosing unit conflicts for traces, limits and conditions, permutations of bounds and units, string capacity boundaries and the loader token budget. Run it from the repository root after compiling the adapter and its dependencies. CTest wiring is pending.

`engine/tests/test_requirements_operation.c` loads both fixtures through the check operation and checks the structured result, deterministic JSON, requirement-ID evidence binding, missing versus failed evidence, duplicate and unit evidence cases, evidence budgets, partial resolution with remaining questions, custom mode names, UTF-8 and escaping errors, unset bounds, `brief: null` and failure paths. `engine/tests/test_requirements_operation_fixtures.cmake` runs that test executable in emit mode and checks the emitted JSON with the CMake JSON parser against the raw fixture facts:

```sh
cmake -DOPERATION_EXE=<test-executable> -DWORK_DIR=<output-dir> -P engine/tests/test_requirements_operation_fixtures.cmake
```

## Shared JSON scanner

Header: `engine/src/json_scan.h`.

The scanner is schema-neutral and reusable by other input adapters. It validates JSON syntax, raw UTF-8, escaped surrogate pairs, depth, token count and byte count. It decodes string keys and values into caller storage, reports decoded length, truncation and embedded NUL, and preserves each number lexeme exactly. It uses no recursion, no dynamic allocation and no floating point. Schema fields, duplicate keys, unknown fields and value limits stay in each adapter. The existing `cp_json_parse` project and profile parser keeps its current contract and behavior.

| Item | Meaning |
| --- | --- |
| `CpJsonScanLimits` | Caller limits: `max_depth` (at most 32), `max_tokens`, `max_bytes`. |
| `CpJsonScanner` | Caller-owned scanner state with fixed depth stack. |
| `CpJsonToken` | Token kind, raw offset and length, number lexeme pointer and length, decoded length, truncation and embedded-NUL flags. |
| `CpJsonScanStatus` | `ok`, `done`, `invalid`, `invalid_utf8`, `invalid_surrogate`, `limit_depth`, `limit_tokens`, `limit_bytes` or `invalid_argument`. |
| `CpJsonTokenKind` | Object and array begin/end, key, string, number, true, false and null. |
| `cp_json_scan_limits_default` | Sets default limits: depth 32, 262144 tokens and 8388608 bytes. |
| `cp_json_scan_init` | Initializes a scan of explicit `text` and `len` bytes with optional limits. |
| `cp_json_scan_next` | Returns the next token, `done` after trailing whitespace, or a sticky error. The caller must call until `done` to reject trailing data. |

A scanner caller must supply a string buffer for decoded keys and strings. When a decoded string is longer than the buffer, `truncated` is true and `decoded_len` gives the full byte length. `has_nul` is true when an escaped `\u0000` produced an embedded NUL. Adapters reject truncated fields or embedded NUL where C strings are required.

## Requirements check operation and machine report

Header: `engine/src/requirements_operation.h`.
The operation is read-only, offline and bounded. It accepts caller-owned text and typed evidence bound to requirement IDs and operating points. It does not read or write files, allocate memory, recurse or grant approval authority.
`ok` means that the requested check ran. It does not mean that a design or a requirement is approved.

| Function | Purpose |
| --- | --- |
| `cp_requirements_check_init` | Clear a caller-owned `CpRequirementsCheckResult`. |
| `cp_requirements_check_run` | Load, validate, resolve, question, evaluate and summarize one request. |
| `cp_requirements_check_write_json` | Write one deterministic JSON document into a caller buffer. |

`CpRequirementEvidence` contains `requirement_id`, `point` and `measured`.
It binds one measured quantity to one requirement ID and operating point.

`CpRequirementsCheckRequest` contains:

- `text` and `len`: the requirements JSON bytes. `len` can be at most `CP_REQ_JSON_MAX_BYTES`.
- `evidence` and `evidence_count`: zero to `CP_REQ_OP_MAX_EVIDENCE` (256) entries bound by requirement ID and operating point. `evidence` can be null when the count is zero. Each requirement accepts at most `CP_REQ_MAX_EVIDENCE` (8) entries. An entry applies only to the requirement with the same ID and only to the indicated operating point.
- `apply_resolution`: when true, apply one load-mode resolution before validation, questions and evaluation.
- `requirement_id`, `point`, `mode` and `resolution_source`: the resolution request. These fields are ignored when `apply_resolution` is false.

`CpRequirementsCheckResult` contains the status, load status, resolution issue, `complete`, `resolution_applied`, `summary`, `error`, `counts`, the decoded document, validation report, questions, evaluation results and the applied trace.
It is caller-owned and is about 172 KiB. Put it in static or long-lived storage when the stack budget is small.

The operation runs these steps in order:

1. It validates the request arguments. A null request, null text, a null evidence pointer with a nonzero count or a count above `CP_REQ_OP_MAX_EVIDENCE` gives `invalid_argument`.
2. It clears the result and calls `cp_requirements_load`. A load failure gives `CP_REQ_OP_LOAD_FAILED`. The result document is empty. The error reason is the load status name, such as `syntax`, `encoding`, `invalid_value`, `invalid_requirement` or `invalid_resolution`. The error message is `Requirements input rejected: <reason>.`
3. When `apply_resolution` is true, it finds the requirement by ID and checks the resolution trace capacity. It copies the affected requirement, calls `cp_requirement_resolve_load_mode` on the copy, validates the copy and commits the requirement and trace together. Remaining `ambiguous_load_mode` diagnostics are acceptable when validating the copy. Any other diagnostic, or a truncated validation report, gives `CP_REQ_OP_RESOLUTION_FAILED`. The result is cleared, the requirement and trace stay unchanged and the input text is never modified. The error reason is the issue name, such as `unknown_requirement`, `unknown_case`, `not_ambiguous`, `invalid_load_mode`, `missing_resolution_source`, `duplicate_condition`, `ambiguous_source` or `limit_exceeded`. A successful resolution that leaves another case ambiguous keeps the committed requirement and trace, and the remaining case stays open.
4. It validates the requirement set with `cp_requirement_set_validate`. Only `ambiguous_load_mode` diagnostics are acceptable and the report must not be truncated. Any other result gives `CP_REQ_OP_VALIDATION_FAILED` with reason `invalid_requirement`. A document with only remaining load-mode ambiguity continues to questions and evaluation.
5. It validates the evidence binding. Each entry must name a requirement ID in the loaded document. An unknown ID gives `CP_REQ_OP_VALIDATION_FAILED` with reason `unknown_requirement`. More than `CP_REQ_MAX_EVIDENCE` entries for one requirement gives `CP_REQ_OP_VALIDATION_FAILED` with reason `limit_exceeded`. The error message is `The measured evidence was rejected: <reason>.` The result is empty on failure.
6. It collects questions for each requirement with `cp_requirement_questions`. The combined list has at most `CP_REQ_MAX_QUESTIONS` items. A full list sets `truncated` to true and `complete` to false. The operation keeps `ok` true.
7. It evaluates each requirement with `cp_requirement_evaluate` and only the evidence entries bound to that requirement ID. Other requirement IDs and other operating points do not supply its cases. A requirement with only untruncated `ambiguous_load_mode` diagnostics evaluates its resolved cases normally and reports each ambiguous case as `NOT CHECKED` with reason `ambiguous_load_mode` and `measured: null`. A failure in a resolved case sets the requirement aggregate state to `FAIL`.
8. It computes deterministic counts and a concise summary. The status is `CP_REQ_OP_OK`.

`apply_resolution` is the caller-facing resolution path. On failure, no requirement, trace, question or evaluation from the request stays in the result.
The input text is `const` and is not changed.

### Machine-readable JSON

The report schema is `copperline.requirements.v1`. The operation is `check_requirements`. Fields use a fixed order and compact separators. Repeated runs on the same request give the same bytes.

Success top-level fields, in order:

| Field | Meaning |
| --- | --- |
| `schema` | `copperline.requirements.v1` |
| `operation` | `check_requirements` |
| `ok` | `true` when the check ran |
| `complete` | `true` when the question list is not truncated |
| `truncated` | `true` when the question list reached its budget |
| `changed` | Always `false`. The operation changes no file. |
| `summary` | One concise summary line |
| `brief` | Decoded brief path or `null` |
| `counts` | Counts described below |
| `requirements` | One object per requirement in document order |
| `questions` | Open questions in requirement and case order |
| `resolutions` | Resolution traces in document order |
| `validation` | Validation diagnostics in report order |

`counts` has these fields, in order: `requirements`, `pass`, `fail`, `not_checked`, `cases_pass`, `cases_fail`, `cases_not_checked`, `questions`, `resolutions` and `validation_issues`.
The first four fields count requirements by aggregate evaluation state. The `cases_*` fields count individual operating cases, including ambiguous cases. Missing evidence gives `not_checked` with a missing reason, such as `missing_measurement`. A measured violation gives `fail` with a reason, such as `below_min` or `above_max`. An ambiguous case gives `not_checked` with reason `ambiguous_load_mode` and `measured: null`. These states stay separate.

Each requirement object has `id`, `subject`, `measurement`, `mandatory`, `state`, `reason` and `cases`.
The `id` is the stable requirement ID. Each case object has `point`, `state`, `reason` and `measured`.
The requirement aggregate uses the failure and missing reasons from its cases in case order.
`measured` is the supplied quantity formatted with its unit, such as `5.4 V`. It is `null` when no evidence was supplied, the unit is missing or unknown, or the case is `ambiguous_load_mode`. A supplied quantity with an incompatible but known unit is still formatted and the case reason is `incompatible_unit`. Evidence supplied for an ambiguous case is ignored and does not change its state, reason or `measured` value.

Each question object has `kind`, `requirement_id`, `subject`, `point`, `condition_name`, `source_reference`, `source_excerpt`, `min`, `max` and `prompt`.
These fields are copied from the typed `CpQuestion`. The source reference and excerpt are the exact selected brief clause.
The question prompt is the same text that `cp_requirement_questions` returns. When a case has no load current bounds, the prompt omits the quantity and asks `is the load continuous or peak?` for the requirement ID and selected source. Unset `min` or `max` values serialize as `null`. A load-mode-only question has no load current bounds and uses both `null` values.

Each resolution object has `requirement_id`, `subject`, `point`, `condition_name`, `source_reference`, `source_excerpt`, `min`, `max`, `resolved_mode` and `resolution_source`.
These fields are copied from the typed `CpResolutionTrace`. `min` and `max` are formatted quantities or `null` when no bounds are stored.

Each validation object has `issue`, `requirement_id`, `index` and `detail`. `issue` is the stable issue name.

An error report has `ok: false`, `complete: false`, `truncated: false`, `changed: false`, a failure summary, an `error` object, `brief: null`, zero counts and empty `requirements`, `questions`, `resolutions` and `validation` arrays.
The `error` object has `category`, `reason` and `message`. `category` is `invalid_input` for rejected input, evidence or resolution. `reason` is a stable load status name, issue name or `invalid_argument`.

`cp_requirements_check_write_json` returns true when the complete document fits the buffer and is null-terminated.
Use a buffer of at least `CP_REQ_OP_JSON_CAP` bytes for every valid result.
When the buffer is too small, the result is uninitialized or an argument is null, the function returns false, sets `out[0]` to zero and sets `len_out` to zero. It never leaves a partial JSON document.

## Public C11 API

Header: `engine/src/requirements.h`.

| Area | Functions |
| --- | --- |
| Initialization | `cp_requirement_init`, `cp_requirement_set_init`, `cp_requirement_report_init`, `cp_question_list_init`, `cp_requirement_result_init`, `cp_requirements_document_init` |
| Units and quantities | `cp_unit_name`, `cp_unit_parse`, `cp_unit_dimension`, `cp_quantity_canonical`, `cp_quantity_compare`, `cp_quantity_format` |
| Measurements and names | `cp_measurement_name`, `cp_measurement_parse`, `cp_measurement_dimension`, `cp_operating_point_name`, `cp_load_mode_name`, `cp_requirement_issue_name`, `cp_evidence_state_name`, `cp_evidence_reason_name`, `cp_requirements_load_status_name` |
| Validation | `cp_requirement_validate_one`, `cp_requirement_set_validate`, `cp_requirement_set_add`, `cp_requirement_requires_stage` |
| Evaluation | `cp_requirement_evaluate` |
| Ambiguity and trace | `cp_requirement_case_is_load_ambiguous`, `cp_requirement_questions`, `cp_requirement_resolve_load_mode` |
| JSON loading | `cp_requirements_load` |
| Check operation | `cp_requirements_check_init`, `cp_requirements_check_run`, `cp_requirements_check_write_json` (header `requirements_operation.h`) |

`CpRequirementsDocument` contains the optional brief path, the decoded `CpRequirementSet` and a fixed array of decoded `CpResolutionTrace` records.

| Load status | Meaning |
| --- | --- |
| `ok` | The complete document decoded and validated. |
| `invalid_argument` | A required argument is null. |
| `syntax` | JSON syntax or trailing-data error. |
| `encoding` | Invalid raw UTF-8 or invalid surrogate sequence. |
| `limit_exceeded` | A documented size, depth, token, string or item limit was exceeded. |
| `duplicate_key` | Two keys in one object decode to the same string. |
| `unknown_field` | A field is not part of the selected object schema. |
| `invalid_schema` | The schema field is missing, wrong or malformed at document level. |
| `invalid_value` | A value has the wrong type, an invalid enum, an invalid unit, an unused or conflicting enclosing unit, or an embedded NUL. |
| `number_precision` | A decimal number cannot be represented exactly in millionths. |
| `number_overflow` | A decimal number does not fit `int64_t` in millionths. |
| `invalid_requirement` | Typed requirement validation failed for a reason other than ambiguous load mode. |
| `invalid_resolution` | A resolution trace is missing required fields or fails trace validation, including quantity dimension, ordering, unit conflicts, unused unit and overflow. |

The modules use fixed storage. They do not allocate memory, use recursion, call the operating system or depend on the network.
Each loop has a fixed bound. Validation stays active in release builds.
The caller owns all structures and checks each result. On failure, `cp_requirements_load` leaves the document initialized and empty.

## Fixed budgets

| Budget | Value |
| --- | ---: |
| Requirements per set | 32 |
| Source clauses per requirement | 4 |
| Conditions per operating case | 12 |
| Operating cases per requirement | 3 |
| Verification methods per requirement | 8 |
| Measured points per evaluation | 8 |
| Evidence entries per check request | 256 |
| Diagnostics per report | 32 |
| Questions per list | 16 |
| Quantity scale | 1,000,000 |
| ID capacity | 32 bytes |
| Source reference capacity | 64 bytes |
| Source excerpt capacity | 160 bytes |
| Subject capacity | 48 bytes |
| Condition name capacity | 32 bytes |
| Method name capacity | 48 bytes |
| Diagnostic detail capacity | 96 bytes |
| Question prompt capacity | 192 bytes |
| Brief path capacity | 256 bytes |
| Resolutions per document | 32 |
| Requirements JSON size limit | 131072 bytes |
| Requirements JSON depth limit | 16 |
| Requirements JSON token limit | 16384 |
| Scanner default depth limit | 32 |
| Scanner default token limit | 262144 |
| Scanner default byte limit | 8388608 bytes |
| Check summary capacity | 192 bytes |
| Check error message capacity | 192 bytes |
| Check error reason capacity | 48 bytes |
| Check error category capacity | 24 bytes |
| Check JSON output budget | 262144 bytes |

`CpRequirementsDocument` is caller-owned and is about 160 KiB including its 32 requirement slots and 32 resolution traces. Place it according to the caller's documented stack budget or keep it in static or long-lived storage.
`CpRequirementsCheckResult` embeds the document and derived results. It is about 172 KiB and uses the same ownership rule.

## Integration boundary

This slice adds only isolated new files:

- `engine/src/json_scan.h`
- `engine/src/json_scan.c`
- `engine/src/requirements.h`
- `engine/src/requirements_internal.h`
- `engine/src/requirements.c`
- `engine/src/requirements_units.c`
- `engine/src/requirements_eval.c`
- `engine/src/requirements_trace.c`
- `engine/src/requirements_json.c`
- `engine/src/requirements_operation.h`
- `engine/src/requirements_operation.c`
- `engine/src/requirements_report.c`
- `engine/tests/test_json_scan.c`
- `engine/tests/test_requirements.c`
- `engine/tests/test_requirements_json.c`
- `engine/tests/test_requirements_operation.c`
- `engine/tests/test_requirements_fixtures.cmake`
- `engine/tests/test_requirements_operation_fixtures.cmake`
- `fixtures/requirements/`
- `docs/requirements.md`

The following shared changes are pending coordinator serialization:

1. Add the new source and header files to the `copperline_core` target in `CMakeLists.txt`. This includes `json_scan.c`, the `requirements*.c` modules, `requirements_operation.c` and `requirements_report.c`.
2. Add standalone CTest entries for `engine/tests/test_json_scan.c`, `engine/tests/test_requirements.c`, `engine/tests/test_requirements_json.c`, `engine/tests/test_requirements_operation.c`, `engine/tests/test_requirements_fixtures.cmake` and `engine/tests/test_requirements_operation_fixtures.cmake` with appropriate production, unit and mandatory labels. Reserve a working directory that contains `fixtures/requirements`. The operation fixture script also needs the operation test executable path and a writable output directory.
3. Migrate `cp_json_parse` callers and fixtures to the shared scanner in a separate reviewed change if required. Keep project and profile behavior compatible during migration.
4. Wire the CLI and MCP operations to read bounded requirements text, call `cp_requirements_check_run` and `cp_requirements_check_write_json`, report questions by ID, accept a resolution request and evaluate evidence bound to requirement IDs and operating points. Map operation statuses to CLI exits. The operation does not read files or parse command-line arguments.
5. Update the host and hosted CI evidence contract when the production target includes these files.

Local evidence for this slice uses strict GCC and Clang C11 builds, GCC and Clang ASan plus UBSan runs, the project Safety-critical clang-tidy policy and Cppcheck.
Hosted CI evidence, coverage measurement, fidelity of the installed CLI and human approval decisions are outside this slice.
