# Rail check

`copperline check rails` examines the current budgets, the supply ranges, the logic levels, the back-power paths, the connector roles and the power sequences of a circuit. It is read-only and offline. It does not need KiCad.

**A pass is evidence for a reviewer. It is not an approval, and it does not verify the design.** The report always has `design_verified: false`, and `not_checked` lists what the check does not examine.

```sh
copperline check rails fixtures/rails/nominal.rails.json
```

The MCP tool `check_rails` with the argument `model` gives the same report. See [MCP server](mcp-server.md).

## Exit status

| Exit | Meaning |
| ---: | --- |
| 0 | Each item in scope has a result, there is at least one item, and no item failed. |
| 1 | Internal or output error. |
| 2 | The model or a source file is not valid. `error` gives the reason and, if it is known, the path in the file. It does not repeat the path of the model. |
| 3 | An item failed, or the check is not complete. |

`complete` is `true` only if at least one item was in scope and each item has a result. An item that the check did not compare is `not_checked`. Only a reviewed statement in `out_of_scope` makes a requirement, a net or the sequences `not_applicable`. `ok` is `true` only for exit 0. A report can have failures and also be incomplete.

## Sources

The rail model names a [schematic plan](schematic-generation.md) and a [requirements file](requirements.md). The plan names the [Circuit JSON file](circuit-json.md) and one [part record](part-evidence.md) for each part.

| Fact | Source |
| --- | --- |
| Components, pins and nets | Circuit JSON |
| Fitted parts, and which record each part uses | Schematic plan |
| Pin types, and the recommended and absolute maximum ratings | Part records |
| Required voltages, currents, times and operating cases | Requirements |
| Everything else | Rail model |

All paths are relative: those of the model to the directory of the model, and those of the plan to the directory of the plan. Each file must be in the directory of the model. Links that leave it are refused.

A source never replaces another one. If two sources disagree, the result is `conflicting_sources` or another blocker, and both statements stay for the reviewer.

## Rail model

The model is JSON with the schema `copperline.rail-model.v1`. See [the example models](../fixtures/rails). An unknown member, a repeated name, an unknown component, pin, rail or requirement, and a unit of another dimension are errors.

| Member | Content |
| --- | --- |
| `schema`, `plan`, `requirements` | The schema and the two paths. Necessary. |
| `cases` | The operating cases to check: `nominal`, `worst_case`, `transient`. Necessary. |
| `rails` | `net`, `return` and `peak_rule` are necessary. Optional: `requirements`, `ready_after`, `ready`. |
| `returns` | `net`, optional `joined` (nets that a part joins to this return), and the capacities `continuous`, `startup`, `peak`. |
| `sources` | `id`, `component`, `kind`, `pins`, `input_pins`, and the numbers of the source. |
| `loads` | `id`, `components`, `pins`, and either the currents `continuous`, `startup`, `peak` or the reason `no_load`. Optional `supply`. |
| `interfaces` | `net`. Optional: `requirements`, and `exclusive`, the reason why only one driver is active at a time. |
| `ports` | `id`, `components`, `pins`, `role`, `supply_pin`, and the levels of the pins. |
| `connectors` | `component`, `mating_part` and `contacts`. |
| `sequences` | `id`, `first`, `then` and `delay`. Optional: `requirements`. |
| `out_of_scope` | One of `net`, `requirement` or `"check": "sequence"`, with a `reason`. |

`evidence` names the document, page or calculation of a declaration. `review` is described [below](#reviews).

### Numbers

Each number is a statement for one or more cases. A list gives different numbers for different cases.

```json
"continuous": [
  {"cases": ["nominal"], "max": 80, "unit": "mA", "evidence": "Data sheet page 22"},
  {"cases": ["worst_case"], "max": 120, "unit": "mA", "evidence": "Data sheet page 22"}
]
```

| Member | Content |
| --- | --- |
| `cases` | The cases of the number. If two numbers of a list have the same case and different values, the result is `conflicting_sources`. |
| `value`, or `min` and `max` | `value` sets both bounds. A bound that is not stated is missing. It is not zero. |
| `unit` | A [unit of the requirements](requirements.md). `efficiency` has none and is above 0 and at most 1. |
| `of_supply` | Only for the levels of a port. The level is this ratio multiplied by the supply voltage, plus the bound. For example, 0.7 with `min: 0` is 70 % of the supply. |
| `rating` | `parameter` and `conditions` of a recommended rating in the part record. The bounds come from the record. |
| `conditions`, `evidence` | Texts. Each number needs evidence of its own or a rating. |

A number is necessary for each case of the model, also if it is optional. For example, a `supply` range that is stated only for `nominal` gives `missing_number` for `worst_case`. A case that a number or a requirement has and `cases` does not list gives the result `scope:case/<case>`.

A number that no rule uses for the kind of its source or the role of its port gives `unused_number`, and it stops each result of the declaration. The same applies to `ready` without `ready_after`.

A number of a load needs `max`. A capacity needs `min`. The other bound does not help. A missing bound gives `missing_bound`.

### Sources and loads

| `kind` | Current from its input | Output voltage |
| --- | --- | --- |
| `external` | None. The supply is outside the circuit. | `voltage` |
| `linear` | The output current and `quiescent` | `voltage` |
| `switching` | The output power divided by the lowest input voltage and the lowest `efficiency`, and `quiescent` | `voltage` |
| `switch` | The output current and `quiescent` | The input less `drop` |
| `pass`: ferrite, fuse, resistor | The output current | The input less `drop` |

- `supply` is the operating range of the input. It is optional for `pass`. If it is stated, for example as the rated voltage of a fuse, the check compares it. `dropout` is the smallest difference between input and output.
- A load counts one time for each component of `components`, for all its `pins` together. The pins must be on one net. A part with two supply rails has two loads.
- A pin can have only one supply declaration. A second one is an error, because its current would count two times.
- The Circuit JSON gives each use of a sheet its own components, so a sheet that is used two times has two loads.
- A part that is not fitted has no current. `not_fitted` lists it.
- A fitted part on a rail without a declaration stops each budget of that rail with `undeclared_load`, and the report names the part. For a part without current, for example a capacitor, use `no_load` with a reason. If such a part states `supply`, the check compares the range for each case.
- The startup sum does not contain the current that charges capacitors, unless a load states it. Each startup result has the assumption `inrush_not_compared`.
- A source and a load of one component must have different identifiers. If two results have the same `id`, the exit status is 2 and `error.reason` is `duplicate_result`.

### Peaks

| Mode | Rule |
| --- | --- |
| `continuous` | The sum of the continuous currents. |
| `startup` | The sum of the startup currents. |
| `peak` with `all_coincide` | The sum of the peak currents. |
| `peak` with `one_at_a_time` | The sum of the continuous currents and the largest rise from continuous to peak. |

Each rail must state its rule. The rule needs evidence, because it depends on the firmware or the circuit. A rail behind a regulator gives its peak to the input rail as one load. A return always adds the peaks of its rails.

### Ports

| `role` | Drives | Receives |
| --- | --- | --- |
| `input` | - | yes |
| `output` | high and low | - |
| `tri_state` | high and low | - |
| `bidirectional` | high and low | yes |
| `open_drain` | low | - |
| `open_drain_io` | low | yes |
| `pull_up` | high, from the rail of `supply_pin` less `drop` | - |

A driver states `voh` (`min`, optional `max`) and `vol` (`max`). A receiver states `vih` (`min`), `vil` (`max`), `input_max` (the highest level in operation) and `unpowered_max` (the highest level without a supply). `supply_pin` gives the supply for `of_supply` and for the back-power check. A resistor needs a load for its rail pin and a port for its signal pin.

- Each fitted pin of a signal needs a port, also a passive pin. Without a port, its effect on the levels is not known, and the result is `undeclared_port`. For a part that does not change the levels, for example a test point, state a load for the pin with the reason `no_load`. The results then have the assumption `no_load_on_signal`.
- There is no role for a pull-down or a divider. Such a net is not checked.
- An input that is connected to a rail or to a return needs a port too, also if a load or the input of a source has the pin. Those declarations state a current, and the port states the limits of the pin. Without a port, `scope:net/<net>` names the pin with `undeclared_port`. The same applies to each other pin with a logic level. A part record with the type `unspecified` is not complete, so `scope:component/<id>` names the part.
- A pin of the type `no_connect` that has a net and no declaration gives `undeclared_load` on a rail, and `undeclared_port` on a signal or on a return. A port cannot correct this, because the type is a conflict with each role. On a rail or a signal, a load with the reason `no_load` is sufficient, but not on a return. Correct the circuit. If the data sheet permits a connection, for example for a pin without an internal connection, the type in the part record is `free`.
- An output, a pull-up or the output of a source on a return is a failure, also without a port. A pin with the type `power_out` on a return, for example the negative output of an isolated converter, is not checked.

The type of the pin in the part record must agree with the role:

| `role` | Types that are a conflict |
| --- | --- |
| `input` | `output`, `power_out`, `tri_state`, `open_collector`, `open_emitter` |
| `output` | `input`, `open_collector`, `open_emitter` |
| `tri_state`, `bidirectional` | `input`, `output`, `power_out`, `open_collector`, `open_emitter` |
| `open_drain`, `open_drain_io` | `input`, `output`, `power_out`, `tri_state`, `open_emitter` |
| `pull_up` | All types except `passive` |

The types `power_in`, `free` and `no_connect` are a conflict with each role. A pin that can drive and that has a load on a rail needs a port too. For another type, for example `bidirectional` for an open drain or `passive` for a contact, the role is an assumption: `pin_role_stated`.

### Contacts

A contact has `pin`, `net`, `role`, `mate_pin` and `mate_role`. The roles are `power_in`, `power_out`, `return`, `signal_in`, `signal_out`, `bidirectional` and `no_connect`. The direction is that of the board: `power_in` supplies the board.

A contact with the role `signal_in`, `signal_out` or `bidirectional` needs a port, because the mating part can drive or load the net. A load with `no_load` does not replace this port, and the result is `undeclared_port`. If a reviewed statement takes the net out of the scope, no port is necessary.

### Time

`ready` is the time from the event `ready_after`, which is the ready time of another rail, to the ready time of the rail. A sequence compares the ready times of two rails. `delay` gives the permitted range of the difference. `delay` needs `min`. With `min: 0` and no `max`, the second rail must not be ready before the first one.

The sequences must connect all rails. `scope:sequence` names each rail without a connection to the first rail of the model. If no other order is necessary, state this with `"check": "sequence"` in `out_of_scope`.

## Reviews

```json
"review": {"reviewer": "R. Example", "date": "2026-07-31", "digest": "fnv1a64:e16e449a94c24d7a"}
```

1. Write the declaration without `review` and run the check. The report gives the digest of each declaration in `declarations`, with `review: "missing"`.
2. A person examines the declaration and its evidence.
3. That person adds the name, the date and the digest.

The digest covers the declaration, the identity and the document of each part that it uses, and each rating that it names. After a change of one of them, the review is `stale` and the results that use it are not checked. A changed net or requirement does not make a review stale, but it changes the results that use it.

The digest finds accidental changes. It is not a signature. Copperline does not know who wrote the review. An agent must not write a review for a person. See [ADR 0006](adr/0006-human-approval.md).

## Ratings

A number with `rating` uses the list `recommended` of the part record. If only `absolute_maximum` has the parameter, the result is `absolute_maximum_only`. **An absolute maximum never replaces a missing operating limit.** The same applies to a number without a rating that is equal to an absolute maximum of the record, if no recommended rating supports it. It also applies to a number that is beyond an absolute maximum of the record and beyond each recommended rating of that dimension. For the capacity of a source, the check compares `min` with the maximum currents of the record. A number without a rating has no parameter, so the check compares it with all ratings of its dimension. It cannot find an absolute maximum that somebody wrote with a lower value or as a ratio of the supply. The reviewer must find that.

## Results

Each result has a stable `id`. The same input gives the same bytes.

| `id` | Comparison |
| --- | --- |
| `rail:<net>/<case>/<mode>` | The demand of the rail with the capacity of its source |
| `return:<net>/<case>/<mode>` | The sum of the rails that come from outside with the capacity of the return |
| `supply:<declaration>/<component>/<case>` | The voltage of the rail with the supply range of a part |
| `dropout:<source>/<case>` | The lowest input less the highest output with the dropout voltage |
| `requirement:<ID>/<case>` | The voltage, the current or the start time with the limits of a requirement |
| `requirement_capacity:<ID>/<case>` | The capacity with a minimum current of a requirement |
| `requirement_load:<ID>/<condition>/<case>` | The capacity with the load for which the requirement applies |
| `drive:<net>` | The drivers: contention, a pull-up for an open drain, an output on a rail |
| `logic_high:<net>/<case>`, `logic_low:<net>/<case>` | The lowest high level with the highest threshold, and the highest low level with the lowest threshold |
| `input_limit:<net>/<case>` | The highest level with the limit of each input |
| `back_power:<net>/<case>` | The highest level with the limit of an input that has no supply |
| `sequence:<id>/<case>` | The difference of two ready times with the permitted range |
| `connector:<component>/<pin>` | The net, the role and the mating contact |
| `scope:net/<net>`, `scope:component/<id>`, `scope:connector/<source>`, `scope:sequence` | An item of the circuit that no declaration covers, or that `out_of_scope` excludes |
| `scope:case/<case>` | A case that a number or a requirement has and that the model does not check |
| `scope:declaration/<declaration>` | A declaration of a fitted part that no other result uses |

| Member | Content |
| --- | --- |
| `state` | `pass`, `fail`, `not_checked` or `not_applicable` |
| `reason` | A code of the tables below |
| `value`, `limit_min` or `limit_max`, `margin` | Exact decimals with a unit. A negative margin is a failure. |
| `limiting` | The component, pin and net that set the limit |
| `counterpart` | The other side: the largest load, or the driver |
| `requirements` | The requirement IDs |
| `assumptions` | Statements that the result uses and does not verify |
| `blockers`, `blocker_count` | What stops the result, at most eight with their subject |
| `inputs` | The indexes of all facts on which the result depends |

A result with several pairs of pins gives the pair with the smallest margin. A voltage level and a threshold of the same rail use the same supply voltage. Levels of different rails are independent.

The back-power check is `not_applicable` if the receiver has power each time that the driver has power: both have the same rail, or the rail of the driver comes from the rail of the receiver.

### Failures

| Code | Meaning |
| --- | --- |
| `over_capacity` | The stated loads take more current than the stated capacity. |
| `supply_below_minimum` | The lowest rail voltage is below the recommended operating range. |
| `supply_above_maximum` | The highest rail voltage is above the recommended operating range. |
| `below_dropout` | The lowest voltage across the regulator is less than its dropout voltage. |
| `outside_requirement` | The value is outside the limits of the requirement. |
| `capacity_below_requirement` | The source cannot supply the current of the requirement. |
| `output_contention` | An output can drive against another output on this net. |
| `missing_pull_up` | An open-drain output has no pull-up on this net. |
| `output_on_rail` | An output or a pull-up is on a rail, or on a return. |
| `high_below_threshold` | The lowest high level is below the input threshold for a high level. |
| `low_above_threshold` | The highest low level is above the input threshold for a low level. |
| `input_above_limit` | The highest signal level is above the recommended input limit. |
| `pull_up_domain` | The pull-up goes to a rail that is too high for this input. |
| `back_power` | The signal is above the limit of this pin while the part has no supply, so it can power the part. |
| `sequence_order` | The second rail can be ready too early. |
| `sequence_late` | The second rail can be ready too late. |
| `wrong_net` | The circuit connects this contact to another net. |
| `wrong_contact_role` | The role of the contact does not agree with the declarations of its net. |
| `source_against_source` | Both sides of the connector supply this contact. |
| `mate_role_mismatch` | The mating contact does not have the opposite role. |
| `duplicate_mate_pin` | Two contacts name the same mating contact. |

### Results that are not checked

| Code | Meaning |
| --- | --- |
| `unreviewed` | The declaration has no complete review. Examine it, and then add the reviewer, the date and the digest of this report. |
| `stale_review` | The declaration or a rating that it uses changed after the review. Examine it again. |
| `missing_evidence` | The statement has no evidence or no reason. |
| `missing_number` | The model does not state this number for the operating case. |
| `missing_bound` | The statement does not have the bound that the worst case needs. |
| `missing_rating` | The part record has no recommended rating with this parameter and these conditions. |
| `absolute_maximum_only` | No recommended operating limit supports this number. The part record has an absolute maximum that the number reaches or that is its only source. An absolute maximum is not an operating limit, and Copperline does not use it as one. |
| `conflicting_sources` | Two sources state different values. Copperline does not select one of them. |
| `incomplete_part_record` | The part record has missing or contradictory statements. Use the command copperline check part. |
| `part_number_conflict` | The circuit states another part number than the part record, and the plan has no override. |
| `pin_role_conflict` | The role of a pin does not agree with its electrical type in the part record. |
| `open_pin` | A pin of the declaration has no net. |
| `split_pins` | The pins of the declaration are on different nets. Use one declaration for each net. |
| `not_on_rail` | The pin is not on a declared rail. |
| `undeclared_load` | A fitted part is on the rail, and no declaration states its current. |
| `no_declared_load` | No fitted load of the rail states a current, so there is nothing to compare. |
| `no_source` | No fitted source supplies the rail. |
| `multiple_sources` | More than one source supplies the rail. This check does not divide the current. |
| `source_cycle` | The rail supplies itself through its sources. |
| `undeclared_return` | The model does not declare the return of the rail. |
| `no_return_current` | No rail with an external source uses this return. |
| `unsupported_polarity` | This calculation does not support a negative voltage. |
| `value_overflow` | The exact result is outside the supported range. |
| `peak_below_continuous` | The stated peak current is less than the continuous current. |
| `case_not_stated` | A requirement or a number has an operating case that the model does not check. |
| `no_rail_for_requirement` | No rail and no sequence names this voltage, current or time requirement. |
| `measurement_not_compared` | This check does not compare a measurement of this type. |
| `ambiguous_load_mode` | The requirement does not say if its current is continuous or a peak. |
| `load_above_requirement` | The stated loads take more current than the load of the requirement. |
| `no_driver` | No declared pin gives this level to the net. |
| `no_receiver` | No declared pin receives this net. |
| `exclusive_drive_not_stated` | More than one pin can drive the net. State why only one of them drives at a time. |
| `missing_supply_pin` | The port needs a supply pin for this level. |
| `no_common_start` | The two rails have no common start event in ready_after. |
| `sequence_not_stated` | No sequence connects this rail to the first rail. State one, or state why no order is necessary. |
| `undeclared_rail` | The net has a power pin, and the model does not declare it. |
| `undeclared_port` | A pin of the net has no declared port, so its effect on the net is not known. |
| `undeclared_interface` | The net connects fitted parts, and the model does not declare it. |
| `undeclared_connector` | The external source has no connector declaration. |
| `undeclared_contact` | The connector declaration does not have this connected pin. |
| `unused_number` | No rule compares this number for the kind or the role of its declaration. Remove it, or correct the kind or the role. |
| `unused_declaration` | No result uses this declaration, so nothing that it states was compared. |

### Results that do not apply

| Code | Meaning |
| --- | --- |
| `out_of_scope` | A reviewed statement excludes this item from the check. |
| `same_domain` | The receiver has power each time that the driver has power. |

### Assumptions

| Code | Meaning |
| --- | --- |
| `peaks_coincide` | All peak currents occur at the same time. |
| `one_peak_at_a_time` | Only one load has its peak at a time, and the others take their continuous current. The rail states this rule. |
| `startup_coincides` | All startup currents occur at the same time. |
| `steady_voltage` | A converter gives its steady output voltage and its stated efficiency in each load mode. |
| `return_path` | The full current of these rails goes through the return, and its pins share the current. |
| `zero_minimum_drop` | No minimum drop is stated, so the highest output voltage is the input voltage. |
| `conditions_not_compared` | The conditions in the evidence were not compared with the operating case. |
| `exclusive_drive` | Only one driver is active at a time, as stated. |
| `dropout_not_stated` | The converter states no dropout, so only its supply range was compared. |
| `driven_to_supply` | Without a stated maximum, the high level of the driver reaches its supply. |
| `net_can_float` | The net has no level while no driver is active. |
| `mating_part` | The contacts of the mating part are as stated. Copperline did not examine that part. |
| `inrush_not_compared` | The current that charges capacitors is only in this sum if a load states it. Its waveform was not compared. |
| `pin_role_stated` | The electrical type of a pin in the part record permits more than one role, so the role is as stated. |
| `no_load_on_signal` | A part on the net has a reason for no load, so its effect on the level was not compared. |

## Changes

`inputs` of the report has one digest for each fact: a declaration, a number, a net, a requirement, a component, the set of cases (`model:cases`) or the set of rails and sequences (`model:sequences`). The digest of a declaration includes its review. A result depends only on its `inputs`. If a fact is not in a result, a change of the fact does not change the result. The function `cp_rail_evaluate` can take the previous check. It copies each result without a changed input and calculates the others. The test compares this with a full evaluation. The command does not store a previous check. A cache is the work of [issue #26](https://github.com/Gopalzz-work/copperline/issues/26).

## Exact values

All values are 64-bit integers with 10^12 steps for 1 V, 1 A or 1 ms. The input has at most six fractional digits, so its conversion is exact. The voltage of `of_supply` and the input current of a switching regulator are products and quotients. They round one time in the direction that makes the margin smaller. No verdict uses a floating-point number. A result outside the range is `value_overflow` and not a pass.

## Limits of the check

The check does not examine these items. `not_checked` lists them in each report, except the stated numbers.

- Temperature, power loss and derating.
- Voltage dips, overshoot, inrush waveforms and the duration of a peak.
- The voltage drop and the current of copper, vias and single connector contacts.
- Rise time, reflections, crosstalk, timing, and the strength of drivers and pull-ups.
- Levels below 0 V.
- The order at power-down.
- Tolerances that the model does not state, and faults.
- The voltage rating of a part with `no_load` and without `supply`.
- The stated numbers in the table below.
- The documents of the evidence, the mating part, and the identity of a reviewer.

The check does not compare these stated numbers, because no other fact of the model reaches them. A check can be complete with a wrong value here.

| Number | Where |
| --- | --- |
| `vil` | An input on a rail |
| `vih`, `input_max`, `unpowered_max` | An input on a return |
| `vih` | A `bidirectional` pin, if no other pin gives a high level to the net |
| `vil` | A `bidirectional` or `open_drain_io` pin, if no other pin gives a low level to the net |
| `input_max`, `unpowered_max` | A pin, if no other pin gives a high level to the net |
| `unpowered_max` | A pin that has its supply each time that the pins that give a high level have theirs |
| `drop` of a pull-up | A net that also has a pin with the role `output` |
| `ready` of a rail | `out_of_scope` excludes the sequences, and no requirement uses the time |

These limits need a person:

- A rail with two sources is `multiple_sources`. The check does not divide the current, also not for sources that never supply at the same time.
- A net has one level. A series resistor or a level shifter between two nets needs a port on each side.
- A rail with an isolated source has its own return. The current through a barrier capacitor is not examined.
- A contact with the role `power_out` supplies the mating board. If its pin has a load with `no_load`, the budget of the rail does not contain the current of that board. State the current in the load.
- A connector that has only signals and no declaration in `connectors` is not recognised, so its contacts are not compared. The check asks for a connector only for an external source.
- The report says that one peak occurs at a time if the rail says so. It cannot prove it.

| Limit | Value |
| --- | ---: |
| Size of the model | 256 KiB |
| Declarations | 320 |
| Numbers | 1536 |
| Names in lists | 2048 |
| Contacts | 512 |
| Rails | 32 |
| Returns | 8 |
| Results | 1536 |
| Ports on one net | 64 |

A model above a limit is refused with `limit_exceeded`. Nothing is cut.

## Uses of the result

| Ticket | Use |
| --- | --- |
| #19 Derating and faults | The `inputs`, the margins and the demand of each part |
| #20 Simulation | The sources, the loads and the assumptions `steady_voltage`, `peaks_coincide` and `startup_coincides` |
| #22 Net classes | The `value` of `rail:<net>/worst_case/continuous` and `peak` |
| #25 Evidence | The hashes of `files` and the digests of `inputs` and `declarations` |
| #26 Changed parts | The dependencies of each result |

## Tests

| Case | Property |
| --- | --- |
| `unit_rail` | Each rule in both directions, each refusal, exact values at the limits, the dependencies of each result, and a partial evaluation that equals a full one for each rule in both directions, for each change of the sequences and for 150 random changes |
| `installed_rail_check` | The values of [the fixture notes](../fixtures/rails/README.md), the exit statuses, unchanged input and equal bytes for equal input |
| `installed_mcp` | The same report through the command and the server |
| `fuzz_replay` | The mode `rail-model`: the reader, the join, all rules and the report |
