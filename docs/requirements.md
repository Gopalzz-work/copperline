# Requirements validation

This document defines the typed engineering requirements model, its validation rules, the public C11 API and the JSON schema for `requirements.json`.
The typed model is separate from connectivity.
It is also separate from the design brief, but it keeps links to brief source clauses.

**Status.** The typed validation core, shared bounded JSON scanner, requirements JSON loader, requirements check operation with machine-readable reporting and the CLI adapter `engine/src/requirements_cli.*` are implemented in `requirements*` and `json_scan.*` files. They are wired into `copperline_core`, the `copperline check requirements` command and the production CTest/CI case lists.
Standalone tests cover the typed core, the scanner, malformed input, decimal boundaries, the delivered fixtures through the C API and the operation report, and the CLI adapter. The fixture oracles check the delivered fixtures and emitted reports with the CMake JSON parser.
The installed case `installed_requirements_cli` exercises the installed executable.
The MCP operation is the tool `check_requirements` of the [MCP server](mcp-server.md). Hosted evidence for the exact candidate and human review remain pending.
Section [Integration boundary](#integration-boundary) lists the remaining boundary.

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
| `has_mandatory` | `bool` | True when the document states `mandatory`. A false value gives `missing_mandatory`. |
| `mandatory` | `bool` | True when the requirement is mandatory. There is no default. |

`CpLimit`, `CpCondition`, `CpOperatingCase`, `CpVerificationMethod`, `CpResolutionTrace` and `CpRequirementsDocument` also have an `omitted` bit mask of `CpOmission` values.
The loader sets a bit for each required member that the document omits. Validation reports each bit as missing information.
Zero means that nothing is omitted. A caller that fills the typed structures leaves the mask at zero. See [Omission masks](#omission-masks).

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
The canonical `int64_t` value sets the largest magnitude. Each scale step above the smallest unit of a dimension divides the range by 1000.
Resistance and capacitance have the largest scale, 10^12, so their largest supported values are small:

| Dimension | Largest magnitude | Largest `value_micro` in the largest unit |
| --- | --- | --- |
| Resistance | 9.223372 Mohm (9223372.036854 ohm) | 9223372 in `Mohm` |
| Capacitance | 9.223372 F (9223372.036854 uF) | 9223372 in `F` |

A resistance of 10 Mohm is not supported in any unit. As a limit, it gives `value_overflow` with the requirement ID. As a measured value, it gives `NOT CHECKED` with reason `value_overflow`. It never gives `PASS` or `FAIL`.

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
Each issue has a class. `cp_requirement_issue_is_missing` returns true for class Missing and false for class Invalid.
`report.has_invalid` is true when an issue of class Invalid occurred. `report.has_missing` is true when an issue of class Missing other than `ambiguous_load_mode` occurred. Both flags also cover the issues that a truncated list does not store.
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
| `CP_REQ_ISSUE_MISSING_SOURCE_REFERENCE` | `missing_source_reference` | Missing | A source clause or a stored trace has no `reference`. |
| `CP_REQ_ISSUE_INVALID_SOURCE` | `invalid_source` | Invalid | A source reference has an invalid token, or an excerpt is not printable. |
| `CP_REQ_ISSUE_DUPLICATE_SOURCE` | `duplicate_source` | Invalid | Two source entries cite the same clause. |
| `CP_REQ_ISSUE_AMBIGUOUS_SOURCE` | `ambiguous_source` | Invalid | More than one source clause matches a condition name. |
| `CP_REQ_ISSUE_MISSING_SUBJECT` | `missing_subject` | Missing | The subject is empty. |
| `CP_REQ_ISSUE_INVALID_SUBJECT` | `invalid_subject` | Invalid | The subject is not printable or is not terminated. |
| `CP_REQ_ISSUE_MISSING_MEASUREMENT` | `missing_measurement` | Missing | The measurement is `CP_MEASUREMENT_NONE`. |
| `CP_REQ_ISSUE_INVALID_MEASUREMENT` | `invalid_measurement` | Invalid | The measurement value is outside the enum. |
| `CP_REQ_ISSUE_MISSING_LIMIT` | `missing_limit` | Missing | Neither a lower nor an upper limit exists. |
| `CP_REQ_ISSUE_MISSING_BOUND` | `missing_bound` | Missing | A quantity condition or a stored trace lacks its minimum, its maximum or both. |
| `CP_REQ_ISSUE_MISSING_VALUE` | `missing_value` | Missing | A quantity object has no `value`. |
| `CP_REQ_ISSUE_MISSING_UNIT` | `missing_unit` | Missing | A quantity has no unit. The unit is `CP_UNIT_NONE`. |
| `CP_REQ_ISSUE_UNKNOWN_UNIT` | `unknown_unit` | Invalid | The unit is not supported. |
| `CP_REQ_ISSUE_INCOMPATIBLE_UNIT` | `incompatible_unit` | Invalid | Units use different dimensions in one limit or range. |
| `CP_REQ_ISSUE_CONTRADICTORY_RANGE` | `contradictory_range` | Invalid | The lower bound is above the upper bound. |
| `CP_REQ_ISSUE_VALUE_OVERFLOW` | `value_overflow` | Invalid | Canonical scaling exceeds `int64_t`. |
| `CP_REQ_ISSUE_MISSING_CASE` | `missing_case` | Missing | The requirement has no operating case. |
| `CP_REQ_ISSUE_MISSING_OPERATING_POINT` | `missing_operating_point` | Missing | An operating case has no `point`. |
| `CP_REQ_ISSUE_DUPLICATE_CASE` | `duplicate_case` | Invalid | The same operating point appears more than once. |
| `CP_REQ_ISSUE_INVALID_OPERATING_POINT` | `invalid_operating_point` | Invalid | The point value is outside the enum. |
| `CP_REQ_ISSUE_MISSING_CONDITION` | `missing_condition` | Missing | An operating case has no conditions. |
| `CP_REQ_ISSUE_MISSING_CONDITION_NAME` | `missing_condition_name` | Missing | A condition name is empty. |
| `CP_REQ_ISSUE_MISSING_CONDITION_KIND` | `missing_condition_kind` | Missing | A condition has a `mode` but no `kind` and no quantity member. |
| `CP_REQ_ISSUE_MISSING_LOAD_MODE` | `missing_load_mode` | Missing | A `load_mode` condition has no `mode`. |
| `CP_REQ_ISSUE_DUPLICATE_CONDITION` | `duplicate_condition` | Invalid | Two conditions in one case have the same name. |
| `CP_REQ_ISSUE_INVALID_CONDITION` | `invalid_condition` | Invalid | A condition name, kind or load mode is invalid. |
| `CP_REQ_ISSUE_AMBIGUOUS_LOAD_MODE` | `ambiguous_load_mode` | Missing | A case is ambiguous about continuous or peak load. |
| `CP_REQ_ISSUE_MULTIPLE_LOAD_MODE` | `multiple_load_mode` | Invalid | A case has more than one load-mode condition. |
| `CP_REQ_ISSUE_MISSING_VERIFICATION` | `missing_verification` | Missing | The requirement has no verification method. |
| `CP_REQ_ISSUE_MISSING_VERIFICATION_NAME` | `missing_verification_name` | Missing | A verification name is empty. |
| `CP_REQ_ISSUE_MISSING_VERIFICATION_KIND` | `missing_verification_kind` | Missing | A verification method has no `kind`. |
| `CP_REQ_ISSUE_INVALID_VERIFICATION` | `invalid_verification` | Invalid | A verification name or kind is invalid. |
| `CP_REQ_ISSUE_DUPLICATE_VERIFICATION` | `duplicate_verification` | Invalid | Two methods have the same name. |
| `CP_REQ_ISSUE_MISSING_MANDATORY` | `missing_mandatory` | Missing | The requirement does not state `mandatory`. |
| `CP_REQ_ISSUE_MISSING_APPROVAL_STAGE` | `missing_approval_stage` | Missing | A method has an empty stage mask. |
| `CP_REQ_ISSUE_INVALID_APPROVAL_STAGE` | `invalid_approval_stage` | Invalid | A method has unknown stage bits. |
| `CP_REQ_ISSUE_TOO_MANY_ITEMS` | `too_many_items` | Invalid | A count field is above its fixed capacity. |
| `CP_REQ_ISSUE_LIMIT_EXCEEDED` | `limit_exceeded` | Invalid | A set or resolution operation exceeds a capacity. |
| `CP_REQ_ISSUE_INVALID_OMISSION` | `invalid_omission` | Invalid | An `omitted` mask has a bit that does not apply to its structure or is not defined. |

The loader also uses `CP_REQ_ISSUE_MISSING_SCHEMA` (`missing_schema`) and `CP_REQ_ISSUE_MISSING_REQUIREMENTS` (`missing_requirements`) for the document, and `CP_REQ_ISSUE_MISSING_SOURCE_EXCERPT` (`missing_source_excerpt`) for stored traces. Their class is Missing. See [Omitted members](#omitted-members).
Stored resolution traces also use `CP_REQ_ISSUE_UNKNOWN_REQUIREMENT`, `CP_REQ_ISSUE_UNKNOWN_CASE`, `CP_REQ_ISSUE_DUPLICATE_RESOLUTION` (`duplicate_resolution`) and `CP_REQ_ISSUE_CONFLICTING_RESOLUTION` (`conflicting_resolution`). Their class is Invalid. See [Stored resolution traces](#stored-resolution-traces).
Resolution operations also use `CP_REQ_ISSUE_INVALID_ARGUMENT`, `CP_REQ_ISSUE_DUPLICATE_CONDITION`, `CP_REQ_ISSUE_LIMIT_EXCEEDED`, `CP_REQ_ISSUE_MULTIPLE_LOAD_MODE`, `CP_REQ_ISSUE_AMBIGUOUS_SOURCE`, `CP_REQ_ISSUE_UNKNOWN_REQUIREMENT`, `CP_REQ_ISSUE_UNKNOWN_CASE`, `CP_REQ_ISSUE_NOT_AMBIGUOUS`, `CP_REQ_ISSUE_INVALID_LOAD_MODE` and `CP_REQ_ISSUE_MISSING_RESOLUTION_SOURCE`.

### Omission masks

These rules apply to a caller that sets an `omitted` mask through the C API. The loader sets only applicable bits.

- A set bit means that the input omitted the member. The bit takes precedence: if the member also has a value, that value counts as not stated.
- Each set bit gives a diagnostic. A structure with a nonzero mask thus fails validation, `cp_requirement_set_add` refuses it, and evaluation gives `NOT CHECKED` without case results.
- A bit that does not apply to its structure, or that is not defined, gives `invalid_omission`. Each structure reports this once. The detail is the structure name and `.omitted`.
- A set bit replaces only the checks that it explains. All other checks still run.

| Structure | Bits that apply (`CP_OMIT_` prefix) | Detail of `invalid_omission` |
| --- | --- | --- |
| `CpLimit` | `UNIT`, `MIN_VALUE`, `MIN_UNIT`, `MAX_VALUE`, `MAX_UNIT` | `limits.omitted` |
| `CpOperatingCase` | `POINT` | `case.omitted` |
| `CpCondition` | `KIND`, `MODE`, `UNIT`, `VALUE`, `MIN`, `MAX` and the `_VALUE` and `_UNIT` bits of `MIN`, `MAX` and `VALUE` | `condition.omitted` |
| `CpVerificationMethod` | `KIND` | `verification.omitted` |
| `CpResolutionTrace` | `ID`, `SOURCE_REFERENCE`, `SOURCE_EXCERPT`, `SUBJECT`, `POINT`, `CONDITION_NAME`, `MODE`, `RESOLUTION_SOURCE`, `UNIT`, `VALUE`, `MIN`, `MAX` and the `_VALUE` and `_UNIT` bits of `MIN` and `MAX` | `resolution.omitted` |
| `CpRequirementsDocument` | `SCHEMA`, `REQUIREMENTS` | `document.omitted` |

`CpRequirement` and `CpSourceClause` have no mask. An empty text or a zero count shows an omission there.

| Check that a bit replaces | Bits |
| --- | --- |
| `missing_unit` of a minimum | `UNIT`, `MIN_UNIT`; also `VALUE`, `VALUE_UNIT` and `MIN` in a condition |
| `missing_unit` of a maximum | `UNIT`, `MAX_UNIT`; also `VALUE`, `VALUE_UNIT` and `MAX` in a condition |
| `contradictory_range` | `MIN_VALUE`, `MAX_VALUE`; also `VALUE`, `VALUE_VALUE`, `MIN` and `MAX` in a condition |
| Range and duplicate checks of a point | `POINT` |
| Range check of a verification kind | `KIND` |
| `ambiguous_load_mode` | `MODE` of a load-mode condition |
| `conflicting_resolution` of a trace member | The bits of that member. A bit of one bound does not replace the check of the other bound. |

A lookup by operating point ignores a case that omits its point, because the zero value of `point` equals `CP_OPERATING_NOMINAL`. A trace that omits its requirement ID or its point does not claim a case.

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
Invalid arguments are a null requirement, null evidence with a nonzero count, or more evidence than the budget. The function then returns `false`, uses reason `invalid_requirement` and replaces any earlier content of a non-null result.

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
It also returns false with an empty list when an ambiguous case omits its point or another member that the question states, such as a load bound. `cp_requirement_validate_one` gives the diagnostics. Only the load mode can be omitted, because the question asks for it.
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
- The operating point must exist in the requirement. An unknown point is rejected with `unknown_case`. A case that omits its point matches no point.
- The case must not omit another member than its load mode. The function rejects it with the validation diagnostics of each other set bit in the case and its conditions.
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
An enclosing `unit` must agree with any endpoint object `unit`.
A trace with a wrong value fails trace validation with `invalid_resolution`. An omitted member is missing information. See [Omitted members](#omitted-members).

### Stored resolution traces

After the requirements pass validation, the loader compares each stored trace with them. It rejects the document with `invalid_resolution` and one diagnostic for each contradiction. The loader does not compare an omitted trace member. It compares the other members, so a wrong bound beside an omitted bound is still a contradiction.
In these diagnostics, `index` is the position in `resolutions` and `detail` starts with `resolution.`.

| Contradiction | Issue | Detail |
| --- | --- | --- |
| No requirement has the ID. | `unknown_requirement` | `resolution.requirement_id` |
| The requirement does not declare the operating case. | `unknown_case` | `resolution.point` |
| An earlier trace answers the same case. | `duplicate_resolution` | `resolution.point` |
| The subject differs. | `conflicting_resolution` | `resolution.subject` |
| The condition name differs. | `conflicting_resolution` | `resolution.condition_name` |
| The source clause differs. | `conflicting_resolution` | `resolution.source_reference` or `resolution.source_excerpt` |
| The load bounds differ. | `conflicting_resolution` | `resolution.bounds` |
| The case has the other load mode. | `conflicting_resolution` | `resolution.resolved_mode` |

The expected fields are those that `cp_requirement_resolve_load_mode` writes. Bounds compare by canonical value, so 2 A and 2000 mA agree.
A trace for a case that is still ambiguous is valid when its other fields agree. It does not answer the question. The case stays `NOT CHECKED` until its load mode is set.
A resolution request for such a case must give the same mode and resolution source as the stored trace. Then the operation applies it and keeps one trace. A different mode or source gives `conflicting_resolution`.
You can store the `resolutions` of a report in the document together with the selected load mode, after you convert `min` and `max`.
A report writes a bound as text or `null`. The document needs a number with a unit. Convert each trace as follows:

- Split the text at its one space. Replace `"3 A"` with `{"value": 3, "unit": "A"}`. The first part is a valid JSON number. Copy it without a change.
- Remove `min` and `max` when they are `null`. A report gives `null` for both or for none.
- Keep all other members. They have the same names and values in the report and in the document.

The converted document loads and gives the same trace. The loader rejects a bound that is text or `null` with `invalid_value`.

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
- A requirement entry accepts `id`, `sources`, `subject`, `measurement`, `limits`, `operating_points`, `verification` and `mandatory`. `mandatory` is a required boolean. The ticket and the specification state no default, so the loader does not assume one. An omitted `mandatory` gives `missing_mandatory` with the requirement ID. A source entry accepts an optional `excerpt` (default empty). Case entries require `point` and `conditions`. A source entry requires `reference`.
- A quantity endpoint is a scalar number or an object with `value` (number) and `unit` (string). A scalar endpoint uses the `unit` field of its enclosing object (`limits`, condition or resolution trace). An enclosing `unit` must equal every endpoint object's `unit`; a different unit is a contradiction, even when the dimensions agree. It does not replace the `unit` of an endpoint object. Limits and conditions reject a contradiction with `invalid_value`. Resolution traces reject it with `invalid_resolution`. An enclosing `unit` without an endpoint means that the bounds are omitted. Limits accept `min`, `max` and optional `unit`; either or both bounds can be present. A condition with no `kind` field or `kind` equal to `quantity` is a quantity condition. A quantity condition uses `min` and `max` with optional `unit`, or a single `value` that sets `min` equal to `max`. A condition with `kind` equal to `load_mode` requires `mode` with value `unspecified`, `continuous` or `peak` and accepts no quantity fields.
- `verification[]` entries require `name`, `kind` and `required_at`. `kind` is `calculation`, `simulation`, `bench`, `inspection` or `review`. `required_at` is an array of stage names: `schematic` or `production`. The parser converts the array to the stage bit mask. It rejects a repeated stage with `invalid_value`.
- A `resolutions` array stores `CpResolutionTrace` records with `requirement_id`, `source_reference`, `source_excerpt`, `subject`, `point`, `condition_name`, optional `min` and `max` (both present or both absent), optional `unit`, `resolved_mode` (`continuous` or `peak`) and `resolution_source`. It does not change the original source clauses in `requirements`. When `min` and `max` are present, both use the Current dimension, use compatible units and satisfy `min <= max` after exact canonical conversion. Equal bounds and compatible scaled current units are valid. Both bounds can be absent together. A trace with another dimension, incompatible units, a reversed range, an overflowing quantity or a conflicting enclosing `unit` fails trace validation with `invalid_resolution`. A trace with only one bound, a `unit` without bounds or a scalar bound without an enclosing `unit` lacks information.
- JSON numbers are converted exactly to `value_micro` with integer arithmetic. The parser removes insignificant leading and trailing zeros, applies the decimal exponent, rejects values that need more than six fractional digits of the stated unit and rejects values outside `int64_t`. For example, `4.75` becomes `4750000` and `2500e-3` becomes `2500000`.
- The loader rejects duplicate keys after decoding, invalid UTF-8, lone or reversed surrogate pairs, trailing data, unknown fields, unsupported units and invalid enum values. String fields must fit their fixed capacities and reject embedded NUL bytes.
- After decoding, the loader runs `cp_requirement_set_validate`. It accepts up to 32 diagnostics of type `ambiguous_load_mode` so an ambiguous document can be questioned and resolved. It rejects all other validation diagnostics. If one diagnostic has class Invalid, the status is `invalid_requirement`. If all have class Missing, the status is `missing_information`. If all are `ambiguous_load_mode` and there are more than 32, the status is `limit_exceeded`: the requirements are not invalid, but they are above a stated limit. These rules use all diagnostics, also those after the first 32. If the requirements are accepted, the loader compares the stored traces with them. If not, it reports only the omitted members of the traces.
- An omitted required member does not stop the parser. A wrong value anywhere in the document takes precedence over an omission.
- `cp_requirements_load` clears the output document before parsing. On failure, it clears the document again and returns a status. It never leaves partial requirements, resolutions or brief state.
- `cp_requirements_load_report` does the same and also gives the diagnostics of a rejected requirement or trace. The report is empty for success and for all other failures.

### Omitted members

An omission is missing information, not invalid input. Each omission gives one diagnostic of class `missing` with the requirement ID and the index. The ID is reported also when `id` is after the incomplete member. If all diagnostics are omissions or open load modes, the category is `missing_information`.
A value that is present but wrong stays invalid, for example an unknown unit, an unknown point, `null` or a wrong type.
An empty string for `id`, `reference`, `subject`, `name`, `requirement_id`, `condition_name` or `resolution_source` counts as omitted.

| Omitted member | Issue | Detail |
| --- | --- | --- |
| `id` | `missing_id` | `id` |
| `sources`, or an empty array | `missing_source` | `sources` |
| `sources[].reference` | `missing_source_reference` | `source.reference` |
| `subject` | `missing_subject` | `subject` |
| `measurement` | `missing_measurement` | `measurement` |
| `limits`, or both `min` and `max` | `missing_limit` | `limits` |
| `limits.unit` for a scalar bound | `missing_unit` | `limits.unit` |
| `value` or `unit` of a limit object | `missing_value` or `missing_unit` | `limits.min.value`, `limits.min.unit`, `limits.max.value` or `limits.max.unit` |
| `operating_points`, or an empty array | `missing_case` | `cases` |
| `operating_points[].point` | `missing_operating_point` | `case.point` |
| `conditions`, or an empty array | `missing_condition` | `conditions` |
| Condition `name` | `missing_condition_name` | `condition.name` |
| Condition `kind`, when `mode` is present | `missing_condition_kind` | `condition.kind` |
| Condition `mode` of a `load_mode` | `missing_load_mode` | `condition.mode` |
| Condition `value`, `min` and `max` together | `missing_bound` | `condition.value` |
| Condition `min` or `max` alone | `missing_bound` | `condition.min` or `condition.max` |
| Condition `unit` for a scalar bound | `missing_unit` | `condition.unit` |
| `value` or `unit` of a condition object | `missing_value` or `missing_unit` | `condition.`, then `min`, `max` or `value`, then `.value` or `.unit` |
| `verification`, or an empty array | `missing_verification` | `verifications` |
| Verification `name` | `missing_verification_name` | `verification.name` |
| Verification `kind` | `missing_verification_kind` | `verification.kind` |
| `required_at`, or an empty array | `missing_approval_stage` | `verification.stages` |
| `mandatory` | `missing_mandatory` | `mandatory` |

The optional members are `brief`, `resolutions`, `excerpt` of a source, one of the two limits, `kind` of a quantity condition and an enclosing `unit` that no scalar bound needs.

A stored trace has the same rules. Its index is the position in `resolutions` and its detail is `resolution.` and the member name:

| Omitted trace member | Issue |
| --- | --- |
| `requirement_id` | `missing_id` |
| `source_reference` | `missing_source_reference` |
| `source_excerpt` | `missing_source_excerpt` |
| `subject` | `missing_subject` |
| `point` | `missing_operating_point` |
| `condition_name` | `missing_condition_name` |
| `min` or `max` alone | `missing_bound` |
| `min` and `max` together, when `unit` is present or the case has a load current (detail `resolution.bounds`) | `missing_bound` |
| `unit` for a scalar bound, or `value` or `unit` of a bound object | `missing_unit` or `missing_value` |
| `resolved_mode` | `missing_load_mode` |
| `resolution_source` | `missing_resolution_source` |

`source_reference` and `source_excerpt` must be present, but they can be empty when no source clause matches the condition.
An omitted `schema` gives `missing_schema` with detail `document.schema`, and an omitted `requirements` gives `missing_requirements` with detail `document.requirements`. They apply to the document, so the ID is empty and the index is 0.

The brief source example in the Phase 1 specification uses a singular `source` string and top-level `conditions`.
This model supports the same facts with `sources` and `operating_points`. The canonical parser accepts only the `sources` and `operating_points` form. A future compatibility adapter can map the singular form to one source and one `nominal` case.

Fixtures:

- [brief](../fixtures/requirements/brief.md)
- [ambiguous requirements](../fixtures/requirements/requirements-ambiguous.json)
- [resolved requirements with three operating points and trace](../fixtures/requirements/requirements-resolved.json)
- [partial requirements with a resolved nominal case and an ambiguous transient case](../fixtures/requirements/requirements-partial.json)

The standalone fixture check reads the three fixture files with the CMake built-in JSON parser and checks the question, trace and partial-resolution facts. Run it from the repository root:

```sh
cmake -P engine/tests/test_requirements_fixtures.cmake
```

`engine/tests/test_requirements_json.c` loads all three delivered fixtures through `cp_requirements_load` and checks questions, resolution, trace, units, cases, partial ambiguity, invalid input, limits and cleared output. It also checks trace quantity dimension, ordering and unit rules, orphan traces, repeated approval stages, enclosing unit conflicts for traces, limits and conditions, permutations of bounds and units, string capacity boundaries and the loader token budget. The CTest target `unit_requirements_json` runs it from the source root so the relative fixture paths resolve.

`engine/tests/test_requirements_operation.c` loads the ambiguous and resolved fixtures through the check operation and builds partial-resolution documents in memory. It checks the structured result, deterministic JSON, requirement-ID evidence binding, missing versus failed evidence, duplicate and unit evidence cases, evidence budgets, undeclared operating cases, missing and invalid information by requirement ID and index, each omitted required member with the ID first and last, wrong values and optional members, the diagnostic capacity with a later invalid item, the resistance and capacitance range, contradictory traces, the resolution round trip, partial resolution with remaining questions, custom mode names, UTF-8 and escaping errors, unset bounds, `brief: null` and failure paths. The CLI tests load the delivered partial fixture. `engine/tests/test_requirements_operation_fixtures.cmake` runs the operation test executable in emit mode and checks the emitted JSON with the CMake JSON parser against the raw fixture facts. The CTest target `unit_requirements_operation_fixtures` runs this oracle with a private build-directory output path:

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

`CpRequirementsCheckResult` contains the status, load status, resolution issue, `complete`, `passed`, `incomplete`, `resolution_applied`, `summary`, `error`, `counts`, the decoded document, validation report, questions, evaluation results and the applied trace.
It is caller-owned and is about 173 KiB. Put it in static or long-lived storage when the stack budget is small.

The operation runs these steps in order:

1. It validates the request arguments. A null request, null text, a null evidence pointer with a nonzero count or a count above `CP_REQ_OP_MAX_EVIDENCE` gives `invalid_argument`.
2. It clears the result and calls `cp_requirements_load_report`. A load failure gives `CP_REQ_OP_LOAD_FAILED`. The result document is empty and nothing is evaluated. The result keeps the diagnostics in `validation`. The error reason is the load status name, such as `syntax`, `encoding`, `invalid_value`, `invalid_requirement`, `invalid_resolution`, `missing_information` or `limit_exceeded`. The error message is `Requirements input rejected: <reason>.`, except for missing information and too many open diagnostics, which have their own messages.
3. When `apply_resolution` is true, it finds the requirement by ID. It copies the affected requirement, calls `cp_requirement_resolve_load_mode` on the copy, validates the copy, compares the trace with a stored trace of the same case, checks the trace capacity and commits the requirement and trace together. A stored trace with the same mode and source is kept and no second trace is added. Remaining `ambiguous_load_mode` diagnostics are acceptable when validating the copy. Any other diagnostic, or a truncated validation report, gives `CP_REQ_OP_RESOLUTION_FAILED`. The result is cleared, the requirement and trace stay unchanged and the input text is never modified. The error reason is the issue name, such as `unknown_requirement`, `unknown_case`, `not_ambiguous`, `invalid_load_mode`, `missing_resolution_source`, `duplicate_condition`, `ambiguous_source`, `conflicting_resolution` or `limit_exceeded`. A successful resolution that leaves another case ambiguous keeps the committed requirement and trace, and the remaining case stays open.
4. It validates the requirement set with `cp_requirement_set_validate`. Only `ambiguous_load_mode` diagnostics are acceptable and the report must not be truncated. Any other result gives `CP_REQ_OP_VALIDATION_FAILED` with reason `invalid_requirement`. A document with only remaining load-mode ambiguity continues to questions and evaluation.
5. It validates the evidence binding. Each entry must name a requirement ID in the loaded document. An unknown ID gives `CP_REQ_OP_VALIDATION_FAILED` with reason `unknown_requirement`. An operating point that the requirement does not declare gives reason `unknown_case`. The operation does not drop the entry, whatever its value is. More than `CP_REQ_MAX_EVIDENCE` entries for one requirement gives `CP_REQ_OP_VALIDATION_FAILED` with reason `limit_exceeded`. The error message is `The measured evidence was rejected: <reason>.` The result is empty on failure.
6. It collects questions for each requirement with `cp_requirement_questions`. The combined list has at most `CP_REQ_MAX_QUESTIONS` items. A full list sets `truncated` to true and `complete` to false.
7. It evaluates each requirement with `cp_requirement_evaluate` and only the evidence entries bound to that requirement ID. Other requirement IDs and other operating points do not supply its cases. A requirement with only untruncated `ambiguous_load_mode` diagnostics evaluates its resolved cases normally and reports each ambiguous case as `NOT CHECKED` with reason `ambiguous_load_mode` and `measured: null`. A failure in a resolved case sets the requirement aggregate state to `FAIL`.
8. It computes deterministic counts and a concise summary. The status is `CP_REQ_OP_OK`.
9. It computes `complete`, `passed` and `incomplete` by [the completion rule](#completion-rule). No other code computes them. The command and the MCP server read them.

`apply_resolution` is the caller-facing resolution path. On failure, no requirement, trace, question or evaluation from the request stays in the result.
The input text is `const` and is not changed.

### Completion rule

A check is complete only if at least one requirement was in scope and each operating case of each requirement has a result, `PASS` or `FAIL`. `complete: false` has one `incomplete_reason`. The first reason that applies is given:

| `incomplete_reason` | Meaning |
| --- | --- |
| `no_requirements` | The document has no requirement. Nothing was checked. |
| `question_limit` | The question list is full, so more questions can exist. |
| `open_questions` | A person must answer a load-mode question. |
| `not_checked` | At least one operating case has no result, for example because no measurement was supplied. |

`complete` does not say that the requirements are met: a complete check can have a failure. A check passes only if it is complete and no requirement failed.

### Machine-readable JSON

The report schema is `copperline.requirements.v1`. The operation is `check_requirements`. Fields use a fixed order and compact separators. Repeated runs on the same request give the same bytes.

Success top-level fields, in order:

| Field | Meaning |
| --- | --- |
| `schema` | `copperline.requirements.v1` |
| `operation` | `check_requirements` |
| `ok` | `true` when the check passed: it is complete and no requirement failed. It is `true` exactly when the exit status is `0`. |
| `complete` | `true` when at least one requirement was in scope and each one has a result. See [the completion rule](#completion-rule). |
| `truncated` | `true` when the question list reached its budget |
| `changed` | Always `false`. The operation changes no file. |
| `incomplete_reason` | Why the check is not complete, or `null` |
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

Each validation object has `issue`, `requirement_id`, `index`, `detail` and `class`. `issue` is the stable issue name. `class` is `missing` when the document does not give the information and `invalid` when the information is wrong or contradictory.
`index` is the zero-based position in `requirements`, or in `resolutions` when `detail` starts with `resolution.`. It is 0 when `detail` starts with `document.`. Use it when `requirement_id` is empty, invalid or not unique.

An error report has `ok: false`, `complete: false`, `changed: false`, a failure summary, an `error` object, `brief: null` and empty `requirements`, `questions` and `resolutions` arrays.
When the loader rejects a requirement or a stored trace, `validation` lists up to 32 diagnostics and `counts.validation_issues` is their number. `truncated` is true when there are more diagnostics than the list can hold. For all other errors, `validation` is empty and `truncated` is false. All other counts are zero.
The `error` object has `category`, `reason` and `message`. `reason` is a stable load status name, issue name or `invalid_argument`. `category` has one of these values:

| Category | Meaning |
| --- | --- |
| `missing_information` | The document is incomplete, but no diagnostic is invalid. This includes diagnostics that the list does not store. `reason` is also `missing_information`. |
| `limit_exceeded` | The document has more than 32 open load modes and no other diagnostic. `reason` is also `limit_exceeded`. |
| `invalid_input` | All other rejected input, evidence or resolutions. This includes the other size limits, which have reason `limit_exceeded`. |

A truncated list does not store a diagnostic after the first 32, but `category` and `reason` include it. For example, a truncated `invalid_input` report can list only missing items. Correct the reported items and run the check again.
The loader does not compare stored traces with incomplete requirements. A contradiction can thus appear after you supply the missing information.

These changes to `copperline.requirements.v1` were made before the first release:

- `complete` is `true` only if at least one requirement was in scope and each one has a result. Before, it was `true` when the question list was not truncated.
- `ok` is `true` only for a complete check without a failure. Before, it was `true` when the check ran. The exit status is `3` when a check ran and did not pass. Before, it was `0`.
- Added: the field `incomplete_reason` after `changed` in a success report. An error report does not have it.
- Added: the last field `class` in each validation object, and the issues `missing_mandatory`, `duplicate_resolution` and `conflicting_resolution`.
- Error reports can have a nonempty `validation`, a nonzero `counts.validation_issues` and `truncated: true`. No field was removed, renamed or moved.
- A document that only lacks information has category and reason `missing_information`. Before, it had `invalid_input` with `invalid_requirement`, `invalid_value`, `invalid_resolution` or `invalid_schema`. The exit code stays `2`.
- Added: the issues for [omitted members](#omitted-members) and the detail prefix `document.`. The issue `invalid_omission` is for C API callers only. No JSON document gives it.
- The command now rejects input that it accepted before: an omitted `mandatory`, a repeated approval stage, a stored trace that contradicts the requirements, and evidence for an undeclared operating case.

`cp_requirements_check_write_json` returns true when the complete document fits the buffer and is null-terminated.
Use a buffer of at least `CP_REQ_OP_JSON_CAP` bytes for every valid result.
When the buffer is too small, the result is uninitialized or an argument is null, the function returns false, sets `out[0]` to zero and sets `len_out` to zero. It never leaves a partial JSON document.

## CLI adapter

Header: `engine/src/requirements_cli.h`.
The adapter in `engine/src/requirements_cli.c` implements the `copperline check requirements <file>` command.
The shared `engine/src/main.c` dispatches `check` to `cp_requirements_cli_run` before `inspect`. `copperline check` and `copperline check <other>` are usage errors with exit `2`.
The unit test `unit_requirements_cli` and the installed case `installed_requirements_cli` exercise the adapter with the delivered fixtures.
The adapter does not read environment settings, start subprocesses or write files.

```text
copperline check requirements <file> [--measure ID POINT VALUE UNIT]... [--resolve ID POINT MODE SOURCE]
copperline check requirements --help
```

- `<file>` is exactly one input path of 1 to 1023 bytes. The path is valid UTF-8 without a control character or a double quote. On Windows it uses printable ASCII only. This matches `cp_platform_path_ok` and `CP_PATH_CAP` (1024 bytes including the terminating NUL).
- `--measure` is repeatable from 0 to `CP_REQ_OP_MAX_EVIDENCE` (256) times. It takes exactly four values:
  - `ID`: requirement ID in the typed model grammar: 1 to 31 characters from `A-Z`, `a-z`, `0-9`, `.`, `_` or `-`.
  - `POINT`: `nominal`, `worst_case` or `transient`.
  - `VALUE`: exact decimal value. The grammar is optional `-`, 1 to 13 decimal digits, and an optional `.` followed by 1 to 6 decimal digits. The adapter rejects `+`, exponent notation, spaces, more than six fractional digits, more than 13 whole digits and values that do not fit `int64_t` in millionths. Examples: `5`, `4.75`, `5000`, `-2.5` and `0.000001`.
  - `UNIT`: one supported unit name from the units table, such as `V`, `mV`, `A` or `degC`.
  Each entry binds one measured quantity to one requirement ID and operating point. An unknown requirement ID fails with `unknown_requirement`. An operating point that the requirement does not declare fails with `unknown_case`. More than eight entries for one requirement fail with `limit_exceeded`. Duplicate entries for the same ID and point stay a check result with `not_checked` and reason `duplicate_measurement`.
- `--resolve` is optional and accepted at most once. It takes exactly four values:
  - `ID`: requirement ID.
  - `POINT`: `nominal`, `worst_case` or `transient`.
  - `MODE`: `continuous` or `peak`. The adapter rejects `unspecified` as an option error.
  - `SOURCE`: nonempty printable non-space token of 1 to 63 characters (ASCII 33 to 126), such as `engineer:review-1`.
  The adapter sets `apply_resolution` on the operation request. Operation failures such as `unknown_requirement`, `unknown_case`, `not_ambiguous`, `ambiguous_source` or `conflicting_resolution` give exit `2` and an error report.
- A value position that contains `--measure`, `--resolve`, `--help` or `-h` is rejected as a missing argument.

Strict option errors occur before the adapter reads `<file>`.
Unknown options, a missing or extra input path, missing option values, invalid IDs, invalid points, invalid modes, invalid sources, invalid quantities, unknown units, more than 256 measure options and duplicate `--resolve` options give exit `2` with an error report.
The error reason is `usage` for syntax and value errors, and `limit_exceeded` for the measure option budget.
`--help` or `-h` as the only argument after `check requirements` writes usage text and exits `0`.

`cp_requirements_parse_quantity` parses one value and unit with integer arithmetic only and clears the output on failure.
The operation receives the parsed `CpQuantity` values. The adapter never uses floating point.

The adapter reads the input file in binary mode with the platform file adapter.
It reads at most `CP_REQ_JSON_MAX_BYTES` (131072) bytes.
An input of 131072 bytes proceeds to the loader. An input of 131073 bytes or more fails with reason `limit_exceeded`.
A missing file gives reason `missing_file`. An unreadable object, such as a directory, gives reason `unreadable_file`.
All file errors have category `invalid_input` and exit `2`.
The adapter never writes to the input file or to any other file. Success reports keep `changed: false`.

The adapter serializes the complete report in a fixed buffer before writing, then writes one compact `copperline.requirements.v1` JSON report to `out` followed by a newline.
It checks every write, the final newline and the flush. Serialization failure returns exit `1` and writes no bytes. An output write or flush failure returns exit `1`. This includes a closed stdout and a pipe without a reader, for reports and for help. Bytes already accepted by `out` before the failure can form a partial report and are not retracted.
Success reports and error reports use the same schema and field order as the operation report.
Repeated calls with the same input and options give the same bytes.
The report error reasons `usage`, `missing_file`, `unreadable_file` and file or option `limit_exceeded` use the same error object shape with category `invalid_input`.

Exit mapping:

- `0`: the check is complete and no requirement failed.
- `3`: the check ran, but a requirement failed or the check is not complete. This includes a file without a requirement, a missing measurement and an open question. The report is on stdout. `check part` uses the same status.
- `2`: invalid option, invalid or incomplete input document, exceeded limit, rejected evidence or rejected resolution.
- `1`: internal error or output failure.

Exit `0` is not an approval. It says only that the supplied measurements agree with the stated limits. The measurements are statements of the caller.

Examples from the repository root (after the shared `main.c` hook is wired):

```sh
copperline check requirements fixtures/requirements/requirements-ambiguous.json
copperline check requirements fixtures/requirements/requirements-ambiguous.json --resolve PWR-01 nominal continuous engineer:review-1
copperline check requirements fixtures/requirements/requirements-resolved.json --measure PWR-01 nominal 5 V --measure PWR-01 worst_case 5.4 V
copperline check requirements fixtures/requirements/requirements-partial.json --measure PWR-01 nominal 5.4 V
```

The ambiguous example exits `3` with one `ambiguous_load_mode` question for `PWR-01`, state `not_checked` and one validation issue.
The resolution example exits `3` with one trace, no remaining question and state `not_checked` with `missing_measurement`.
The resolved example exits `3` with aggregate `fail` reason `above_max`: the nominal case is `pass` with `5 V`, the worst-case case is `fail` with `5.4 V`, and the transient case is `not_checked` with `missing_measurement`. This shows `FAIL` precedence and independent cases.
The partial example exits `3` with aggregate `fail` reason `above_max` for the nominal case and a remaining `not_checked` transient case with reason `ambiguous_load_mode`, question, validation issue and `measured: null`.
Adding `--resolve PWR-01 transient continuous engineer:review-1` to the partial example keeps the nominal failure and resolves the transient question.

`engine/tests/test_requirements_cli.c` covers quantity parsing boundaries, strict option errors before read, help, file errors, path and option value lengths, the delivered fixture reports, `FAIL` precedence beside ambiguity, resolution, deterministic output, null arguments, the 256/257 measure option budget and fixture preservation.
`engine/tests/case_requirements_cli.cmake` is the installed CLI case registered as `installed_requirements_cli`.
It checks help, the delivered fixtures, resolution, measurement states, partial-resolution precedence, the exact 131072 byte read boundary, 131073 byte rejection, missing and unreadable file errors, malformed JSON, option errors before read, path and source length limits, ambiguous source refusal, evidence limits, evidence for undeclared cases, missing and invalid information by requirement ID and index, each omitted required member, the diagnostic capacity with a later invalid item, contradictory stored traces, the resolution round trip, deterministic output and unchanged fixture and work directories.

### Stack budget, static storage and desktop exception

The adapter uses fixed static storage for the single-threaded desktop CLI:

- `CpRequirementsCheckResult` (about 173 KiB).
- Input text buffer (`CP_REQ_JSON_MAX_BYTES + 1`, 131073 bytes).
- Output JSON buffer (`CP_REQ_OP_JSON_CAP`, 262144 bytes).
- Evidence array (`CP_REQ_OP_MAX_EVIDENCE`, 256 entries).

The adapter is not reentrant. It uses no dynamic allocation, recursion, variable-length arrays, floating point or OS-specific calls.
File access stays in the platform adapter. All loops have fixed bounds. Validation stays active in release builds.
Error paths leave the static result initialized and produce an error report.

The operation, loader and core modules use caller-owned storage. `CpRequirementsDocument` is about 160 KiB and `CpRequirementsCheckResult` about 173 KiB. Callers must place these objects in static or long-lived storage or add their size to the caller stack budget.
Internal frames use bounded automatic storage. The documented per-function internal frame budget is 16384 bytes and the internal call-path budget is below 32768 bytes above caller-owned document and result storage. [stack-use.sh](../.github/checks/stack-use.sh) measures the Linux program with GCC and `-O3`, without the C library and calls through a pointer, and the static checks run it. Measured with GCC 16.2.0 `-O2 -fstack-usage` on the Windows host, the largest single frame was `op_apply_resolution` at 9616 bytes; `op_collect_questions` used 9232 bytes, the loader entry `req_run` 5600 bytes, `cp_requirement_evaluate` 4784 bytes, `cp_requirement_resolve_load_mode` 656 bytes, `cp_requirements_check_write_json` 336 bytes, `cp_requirements_cli_run` 304 bytes and `cp_requirements_check_run` 288 bytes. WSL Clang 21.1.8 `-O2 -fstack-usage` measured `cp_requirements_check_run` at 14056 bytes after inlining, `cp_requirements_load` at 5480 bytes and `cp_requirement_evaluate` at 4760 bytes. After the diagnostics reached the error report, GCC 13.3.0 and Clang 18.1.3 on Ubuntu 24.04 measured similar maxima, `op_apply_resolution` at 9616 bytes and `cp_requirements_check_run` at 14088 bytes. `cp_requirements_load`, which holds an unused report, used 4656 bytes. These two compilers were measured again after the loader reported omitted members. Recorded stack-usage logs are part of the ticket verification evidence. Tests that place `CpRequirementsCheckResult` or `CpRequirementsDocument` on the stack need at least 256 KiB of stack above the internal frames. The CLI adapter's own frames stay near 0.3 KiB because its large objects are static.

Power of Ten rule 5 (assertions): this Desktop target uses explicit checked error returns instead of runtime assertions.
Record this as a desktop exception note. Do not add an assertion library.
Residual risk: a defect that violates an unchecked internal invariant would not stop at an immediate assertion. The mitigation is release-active validation, checked return values, strict warnings as errors, static analysis and bounded tests. Local verification includes strict GCC and Clang C11 builds, WSL GCC and Clang ASan plus UBSan runs of the full CTest suite including the five requirement unit tests, both fixture oracles and the installed cases, clang-tidy with the Safety-critical policy, Cppcheck, and the installed CLI tests. The installed POSIX descriptor case closes stdout and checks that `check requirements` exits `1` with no captured report; unit tests cover null output and null arguments, and the installed case covers malformed JSON. These tool results do not prove Power of Ten, CERT C or MISRA C compliance. This note records a Desktop exception; it grants no waiver for other targets or approval for a design.

## Public C11 API

Header: `engine/src/requirements.h`.

| Area | Functions |
| --- | --- |
| Initialization | `cp_requirement_init`, `cp_requirement_set_init`, `cp_requirement_report_init`, `cp_question_list_init`, `cp_requirement_result_init`, `cp_requirements_document_init` |
| Units and quantities | `cp_unit_name`, `cp_unit_parse`, `cp_unit_dimension`, `cp_quantity_canonical`, `cp_quantity_compare`, `cp_quantity_format` |
| Measurements and names | `cp_measurement_name`, `cp_measurement_parse`, `cp_measurement_dimension`, `cp_operating_point_name`, `cp_load_mode_name`, `cp_requirement_issue_name`, `cp_evidence_state_name`, `cp_evidence_reason_name`, `cp_requirements_load_status_name` |
| Validation | `cp_requirement_validate_one`, `cp_requirement_set_validate`, `cp_requirement_set_add`, `cp_requirement_requires_stage`, `cp_requirement_issue_is_missing` |
| Evaluation | `cp_requirement_evaluate` |
| Ambiguity and trace | `cp_requirement_case_is_load_ambiguous`, `cp_requirement_questions`, `cp_requirement_resolve_load_mode` |
| JSON loading | `cp_requirements_load`, `cp_requirements_load_report` |
| Check operation | `cp_requirements_check_init`, `cp_requirements_check_run`, `cp_requirements_check_write_json` (header `requirements_operation.h`) |

`CpRequirementsDocument` contains the optional brief path, the decoded `CpRequirementSet` and a fixed array of decoded `CpResolutionTrace` records.

| Load status | Meaning |
| --- | --- |
| `ok` | The complete document decoded and validated. |
| `invalid_argument` | A required argument is null. |
| `syntax` | JSON syntax or trailing-data error. |
| `encoding` | Invalid raw UTF-8 or invalid surrogate sequence. |
| `limit_exceeded` | A documented size, depth, token, string or item limit was exceeded, or more than 32 load modes are open. |
| `duplicate_key` | Two keys in one object decode to the same string. |
| `unknown_field` | A field is not part of the selected object schema. |
| `invalid_schema` | The `schema` field has the wrong value. |
| `invalid_value` | A value has the wrong type, an invalid enum, an invalid unit, a conflicting enclosing unit, contradictory condition members, or an embedded NUL. |
| `number_precision` | A decimal number cannot be represented exactly in millionths. |
| `number_overflow` | A decimal number does not fit `int64_t` in millionths. |
| `invalid_requirement` | Typed requirement validation reported an issue of class Invalid. |
| `missing_information` | The document, its requirements or its stored traces have only issues of class Missing, and not only ambiguous load modes. |
| `invalid_resolution` | A resolution trace fails trace validation, including quantity dimension, ordering, unit conflicts and overflow, or it contradicts the requirements. |

The modules use fixed storage. They do not allocate memory, use recursion, call the operating system or depend on the network.
Each loop has a fixed bound. Validation stays active in release builds.
The caller owns all structures and checks each result. On failure, `cp_requirements_load` and `cp_requirements_load_report` leave the document initialized and empty.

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
| CLI evidence options | 256 per command |
| CLI resolution options | 1 per command |
| CLI quantity whole digits | 13 |
| CLI quantity fractional digits | 6 |
| CLI input read limit | 131072 bytes (131073 byte buffer) |
| CLI static JSON output buffer | 262144 bytes |
| Internal requirement frame budget | 16384 bytes per function (measured maxima 9616 bytes GCC, 14088 bytes Clang) |
| Internal requirement call-path budget | Below 32768 bytes above caller-owned document and result storage |

`CpRequirementsDocument` is caller-owned and is about 160 KiB including its 32 requirement slots and 32 resolution traces. Place it according to the caller's documented stack budget or keep it in static or long-lived storage.
`CpRequirementsCheckResult` embeds the document and derived results. It is about 173 KiB and uses the same ownership rule.
The CLI adapter keeps this result and the other large CLI buffers in static storage because the desktop CLI is single-threaded and non-reentrant.

## Integration boundary

The lists in this section describe the ticket #6 change against `f68f722`. The later merge with tickets #4 and #5 changed these points:

- Ticket #5 and ticket #6 carried byte-identical copies of `json_scan.c`, `json_scan.h` and `test_json_scan.c`. The tree keeps one scanner and one test source. Both mandatory CTest names, `json_scan_unit` and `unit_json_scan`, run that one test program.
- The ticket #6 seeds `duplicate-keys.json` and `valid-object.json` had the same names as different ticket #5 seeds. They are now `duplicate-keys-flat.json` and `valid-nested-object.json`. No seed was removed.
- After ticket #6, the fuzz harness had 12 modes and the owned-source lists had 24 POSIX/common sources. Ticket #8 adds five modes and 11 sources; see [part evidence](part-evidence.md).
- `engine/coverage-baseline.json` keeps the thresholds of all tickets. Its recorded snapshot has counts for all owned sources. The snapshot was measured in a local Ubuntu 24.04 container and is not a hosted export. `engine-coverage.sh` also checks that the four instrumented requirements test programs exist. This is an existence check. The coverage mapping comes from the `copperline` program only.

The ticket #6 integration changes against `f68f722` add 44 files and modify 19 shared files. This D1 documentation correction also modifies the existing `docs/inspect-cli.md` and `docs/manual-review-c11.md`; it changes no product, test, fixture, build or CI file.

### Added files (44)

Production, test, fixture and documentation files (28):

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
- `engine/src/requirements_cli.h`
- `engine/src/requirements_cli.c`
- `engine/tests/test_json_scan.c`
- `engine/tests/test_requirements.c`
- `engine/tests/test_requirements_json.c`
- `engine/tests/test_requirements_operation.c`
- `engine/tests/test_requirements_cli.c`
- `engine/tests/case_requirements_cli.cmake`
- `engine/tests/test_requirements_fixtures.cmake`
- `engine/tests/test_requirements_operation_fixtures.cmake`
- `fixtures/requirements/brief.md`
- `fixtures/requirements/requirements-ambiguous.json`
- `fixtures/requirements/requirements-resolved.json`
- `fixtures/requirements/requirements-partial.json`
- `fixtures/requirements/README.md`
- `docs/requirements.md`

Fuzz corpus seeds (16):

- `engine/fuzz/corpus/json-scan/deep-nesting.json`
- `engine/fuzz/corpus/json-scan/duplicate-keys-flat.json`
- `engine/fuzz/corpus/json-scan/invalid-surrogate.json`
- `engine/fuzz/corpus/json-scan/long-string.json`
- `engine/fuzz/corpus/json-scan/trailing-garbage.txt`
- `engine/fuzz/corpus/json-scan/truncated-string.txt`
- `engine/fuzz/corpus/json-scan/valid-nested-object.json`
- `engine/fuzz/corpus/requirements-json/deep-nesting.json`
- `engine/fuzz/corpus/requirements-json/duplicate-key.json`
- `engine/fuzz/corpus/requirements-json/invalid-resolution.json`
- `engine/fuzz/corpus/requirements-json/invalid-schema.json`
- `engine/fuzz/corpus/requirements-json/truncated.txt`
- `engine/fuzz/corpus/requirements-json/unknown-field.json`
- `engine/fuzz/corpus/requirements-json/valid-ambiguous.json`
- `engine/fuzz/corpus/requirements-json/valid-partial.json`
- `engine/fuzz/corpus/requirements-json/valid-resolved.json`

### Shared changes (19 modified files)

1. `CMakeLists.txt` adds `json_scan.c`, `requirements.c`, `requirements_units.c`, `requirements_eval.c`, `requirements_trace.c`, `requirements_json.c`, `requirements_operation.c`, `requirements_report.c` and `requirements_cli.c` to `copperline_core`. It adds strict ISO C11 CTest targets `unit_json_scan`, `unit_requirements`, `unit_requirements_json`, `unit_requirements_operation` and `unit_requirements_cli`, the fixture oracles `unit_requirements_fixtures` and `unit_requirements_operation_fixtures`, and the installed case `installed_requirements_cli`. The unit and oracle tests use labels `production;unit;mandatory`; tests that read relative fixture paths run from the source root.
2. `engine/src/main.c` includes `requirements_cli.h`, dispatches `check` to `cp_requirements_cli_run` after `--version` and `--help` and before `inspect`, and lists `copperline check requirements <file>` in usage and usage-error recovery. `inspect` behavior is unchanged.
3. `engine/tests/required_cases.cmake` adds the eight #6 test names (`unit_json_scan`, `unit_requirements`, `unit_requirements_json`, `unit_requirements_operation`, `unit_requirements_cli`, `unit_requirements_fixtures`, `unit_requirements_operation_fixtures` and `installed_requirements_cli`) to the shared mandatory list. `.github/checks/production-evidence.cmake`, `.github/checks/check-junit.cmake`, `.github/checks/msvc-engine.ps1` and the engine matrix scripts enforce this shared list.
4. `engine/tests/owned_sources.cmake` and `.github/checks/engine-static.sh` add the nine #6 production sources, for 24 owned POSIX/common sources each after the merge. `engine/coverage-baseline.json` adds per-file thresholds for the nine #6 sources; existing per-file and total thresholds are unchanged.
5. Fuzz and replay: `engine/tests/fuzz_parsers.c` adds the `json-scan` and `requirements-json` modes. With the ticket #5 `circuit-json` mode there are 12. `engine/tests/case_fuzz_replay.cmake` requires 12 modes and a non-empty corpus per mode. `.github/checks/engine-fuzz.sh` runs bounded AFL++ sessions for all 12 modes. `.github/checks/engine-fuzz-test.sh` expects `modes_completed:12`. The 16 new corpus seeds are listed above.
6. CI and local verification: `.github/workflows/verify.yml`, `.github/checks/verify.sh`, `.github/checks/verify-diagnostics-test.sh` and `.github/checks/production-evidence-test.cmake` add the new sources, tests and mutation cases (the `missing_requirements_case`, skipped and failed proofs use `installed_requirements_cli`, `unit_requirements_json` and `unit_requirements_cli`). `.github/checks/verify.sh` also runs the installed `check requirements` example and checks its JSON. `engine/tests/case_posix_descriptors.cmake` covers closed stdout for `check requirements`.
7. Documentation and metadata: `docs/agents/regression-properties.md` records all issue #6 fixed-bug properties, the PR #45 integration rows and links the mandatory jobs that enforce them. `CHANGELOG.md`, `README.md` and `docs/README.md` document the requirements command and its reference page.

Remaining boundary (outside ticket #6):

1. Ticket #24 added the MCP operation. The command and the MCP server call `cp_requirements_check_file` in `requirements_input.c`, which uses `cp_requirements_check_run`. The MCP server does not call the CLI adapter.
2. Migrate `cp_json_parse` callers and fixtures to the shared scanner in a separate reviewed change if required. Keep project and profile behavior compatible during migration; the existing `cp_json_parse` parser is unchanged.
3. Hosted CI results for the exact candidate revision, coverage and fuzzing evidence and human review remain pending. Local evidence and agent checks do not authorize merge or grant approval.
