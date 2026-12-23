# Stress check

`copperline check stress` compares the voltage, the current, the loss and the temperature of each part with its derated limits. It calculates the tolerance of resistor networks. It also follows open, short, reverse-input, surge and ESD faults to all pins that they reach. It is read-only and offline. It does not need KiCad.

**A pass is a calculation. It is not a test or an approval, and it shows no EMC or safety compliance.** The report always has `design_verified: false`, and `compliance` always has `not_assessed`.

```sh
copperline check stress fixtures/stress/nominal.stress.json
```

## Exit status

| Exit | Meaning |
| ---: | --- |
| 0 | Each item in scope has a result, there is at least one item, and no item failed. The [rail check](rail-check.md) of the same circuit also passes. |
| 1 | Internal or output error. |
| 2 | The model or a source file is not valid. `error` gives the reason and, if it is known, the path in the file. It does not repeat the path of the model. |
| 3 | An item failed, or the check is not complete. |

`ok` is `true` only for exit 0. A report can have failures and also be incomplete.

## Sources

The stress model names a [rail model](rail-check.md), and the rail model names the plan and the requirements. The check uses these facts from there:

| Fact | Source |
| --- | --- |
| Pins, nets and fitted parts | Circuit JSON and the schematic plan |
| Voltage and current of each rail, and the levels of each signal | Rail check |
| Recommended ratings and absolute maximum ratings | Part records |
| Ambient temperature that the design must support | Requirements, condition `ambient` |
| Everything else | Stress model |

If the rail check has no value for a rail, the results that need it are `rail_check`, and the blocker has the reason of the rail check. All paths are relative and stay in the directory of the model.

## Stress model

The model is JSON with the schema `copperline.stress-model.v1`. See [the example models](../fixtures/stress). An unknown member, a repeated identifier, an unknown component, pin, policy or source, and a unit of another dimension are errors.

| Member | Content |
| --- | --- |
| `schema`, `rails` | The schema and the path of the rail model. Necessary. |
| `environment` | `ambient`: the temperatures around the parts for each operating case. |
| `policies` | The derating rules of the project. |
| `parts` | The stress and the limits of each part. |
| `networks` | Feedback networks and dividers of two resistors. |
| `withstands` | The voltages that pins survive during a fault. |
| `protections` | Clamps, barriers and current limits. |
| `faults` | The faults to follow. |
| `exclusions` | A `component`, an optional `fault` and a `reason`. Without `fault`, the part needs no declaration in `parts`. Or a `net` that the rail model excludes, and a `reason`. Or a `component`, a passive `pin` without a port, and a `reason`. |

Each declaration has a `review`, as in the [rail model](rail-check.md#reviews). The report gives the digest of each declaration. An agent must not write a review for a person.

### Numbers

A number is as in the rail model: `cases`, then `value` or `min` and `max`, `unit` and `evidence`. A list gives different numbers for different cases. A `rating` names a rating of the part record:

```json
"limit": {"cases": ["worst_case"], "rating": {"list": "recommended", "parameter": "power", "conditions": "ambient up to 70 degC"}}
```

`list` is `recommended` or `absolute_maximum`. An absolute maximum is not an operating limit. Copperline uses it for a derated limit only with a policy that reduces it. Without such a policy, the result is `absolute_maximum_only`. The check also finds a limit that somebody copied from an absolute maximum.

### Policies

`quantity` is `voltage`, `current`, `power` or `temperature`. The first three have `factor`, above 0 and at most 1. A temperature has `margin_k`, which the check subtracts from the highest limit. Each limit names its policy, and the report cites it with its evidence.

### Parts

`id`, `components`, an optional `resistance`, and one member for each quantity:

| Member | `voltage` | `current` | `power` | `temperature` |
| --- | :---: | :---: | :---: | :---: |
| `applied`: a stated number | yes | yes | yes | |
| `between`: two pins | yes | | | |
| `source` and `mode`: a source of the rail model | | yes | yes | |
| `from`: `voltage`, `current` or `voltage_and_current` | | | yes | |
| `limit`, `policy` | yes | yes | yes | yes |
| `curve` | yes | yes | yes | |
| `thermal_resistance`, in K/W to the ambient | | | | yes |
| `not_relevant`: the reason, and no other member | yes | yes | yes | yes |

- `between` is the voltage of the first pin less that of the second. A signal has 0 V to its highest level. If the limit has a lowest value, both ends are compared with their sign, so give the pins in the order of the rating. A lowest value above zero, such as that of a supply, gives `below_rating`, and the policy does not change it. A limit with one `value` is a highest value. With `applied`, the check compares only the highest value. Without a lowest value, the check compares the larger distance from zero with the highest value. A limit with a negative highest value is `negative_limit`.
- Each part has one voltage comparison. For a second voltage, such as drain to source beside gate to source, use `withstands` or examine it separately.
- `source` is for a part with one source. If the part has another source of the rail model, the result is `other_source`: state the current and the loss for all its sources with `applied`.
- `source` takes the demand of the rail behind the source. The loss of a linear regulator is (highest input - lowest output) x current. The loss of a switching regulator is the output power x (1 - efficiency) / efficiency. The loss of a switch or a series part is its drop x current. The current of the regulator itself is added.
- `from: voltage` is V x V / R with the lowest resistance. `from: current` is I x I x R with the highest one.
- `resistance` has `value`, `unit`, `tolerance`, `aging`, `drift_per_k`, `reference_temperature` and `evidence`. The three changes multiply. If the circuit states another value in `resistance`, `display_resistance` or `display_value`, or if the plan has another `value`, the result is `resistance_conflict`. A `display_value` with a digit that the check cannot read as a value, such as `22 kilohm`, has the same result. `4k7` and `4700` are the same value. A value that the plan overrides is not compared. Only the resistance is compared: a tolerance or a rating in the same text, for example `10k 5%`, is not, so the reviewer must compare it with `tolerance`.

A curve has a limit for each ambient temperature. The points are in rising order, and the check uses straight lines between them.

```json
"curve": {"against": "ambient", "unit": "mW", "evidence": "Data sheet page 2, figure 1",
  "points": [{"temperature": -55, "limit": 125}, {"temperature": 70, "limit": 125}, {"temperature": 155, "limit": 0}]}
```

The derated limit is the smaller of `limit` and the lowest point of the curve in the ambient range, multiplied by the factor of the policy. The curve must have the full ambient range, unless its last limit is zero. A loss below a nominal rating is not sufficient: without a curve and without a thermal resistance with a temperature limit, the result is `insufficient_thermal_data`.

The highest temperature of a part is the ambient temperature plus the loss multiplied by the thermal resistance. A part without a thermal resistance has the ambient temperature.

### Networks

| `kind` | Output | Limit |
| --- | --- | --- |
| `feedback` | `reference` x (1 + top / bottom) | The voltage of the source in the rail model, and `output` if the model has it |
| `divider` | The voltage of the upper net x bottom / (top + bottom) | `output` |

`top` and `bottom` are components with a `resistance` in `parts`. Copperline compares their connections with the circuit. Thus the voltage of a rail and the parts that set it cannot be different without a failure.

Each other part on the tap can change the output. The regulator of a `feedback` network and a pin with the role `input` in the rail model are permitted. Another part is `network_load`, unless the optional `no_current` names it. Use this list only for a part without a steady current, such as a feed-forward capacitor.

The rail model has no role for a divider, so its `out_of_scope` must exclude the net of the tap, also for a `feedback` network. For a divider, `exclusions` of the stress model needs this net too, with the reason. A pin on an excluded net has no port. Thus name the part of a signal input on the tap in `no_current`, if its leakage current is small enough for the tolerance of `output`.

### Withstand

`components`, `pins`, and one of these:

- `survives`: the lowest and the highest voltage to the return that the pin survives during a fault. An absolute maximum is permitted here.
- `esd`: the highest discharge level of the pin, with its `standard`.
- `not_exposed`: the reason why the voltage does not stress the pin.

### Protection

| `kind` | Members | Faults |
| --- | --- | --- |
| `clamp` | `clamp` (the voltage range that stays), `pulse_current` for a surge, `esd` for a discharge, `standard` | `surge`, `esd` |
| `barrier` | `blocks` (the voltages that it blocks), `let_through` (what stays behind it) | `reverse_input`, `surge`, `esd`, `short`, `open` |
| `current_limit` | `fault_current` (the highest current), `path_current` (what the path takes) | `short` |

A clamp protects only if its rating has the same `standard` text as the fault, if its rating is sufficient, and if the circuit connects it between the net and a return. A clamp that is too weak can fail open, so the full level stays on the net. A clamp with a voltage inside the normal range of its net is `clamp_below_supply`. If the normal voltage of the net is not known, the result is `unknown_net_voltage`.

A barrier with only negative voltages in `blocks` lets positive voltages through. If `blocks` starts away from zero, the voltages between zero and that start also go through.

A part can have a clamp rating for each test standard. Two protections of the same kind, for the same part, fault and standard, are refused. A part that starts the fault gives no protection.

### Faults

| `kind` | Members | Start |
| --- | --- | --- |
| `open` | `component`, `pins` | The pins have no connection. |
| `short` | `component`, two `pins` | The nets of the pins are connected. |
| `reverse_input` | `component`, `pins` | The voltage of the pin has the opposite sign. |
| `surge` | `component`, `pins`, `level`, `impedance`, `standard` | The level is on the pin. On a rail, the range starts at the lowest normal voltage. On a signal, it starts at 0 V. |
| `esd` | `component`, `pins`, `level`, `standard` | The largest magnitude of the level is on the pin with both signs. |

The check follows the fault from net to net:

1. A clamp on a net limits the voltage.
2. A series part of the rail model, such as a transistor, a ferrite or a fuse, takes the voltage to its other side in both directions. A barrier changes only what goes from its input to its output. In the other direction, the full voltage stays. Only a source of the rail model has a stated input. For another part, a barrier that does not block both signs is `barrier_without_input`.
3. A regulator keeps the fault from its output only if its own input survives the voltage. If not, its output can have the full input voltage.
4. A regulator can conduct from its output to its input. If its output has more than the normal input voltage, or if its output pin does not survive, the voltage goes to its input.
5. A regulator without its feedback or its return can give its input voltage. This also applies to an open or shorted resistor of its `feedback` network. A short from the tap to another net also puts the voltage of that net on the tap.
6. Another part with two pins takes the voltage to its other side. This also applies to the part on which a surge or a discharge starts.
7. A driver or a pull-up takes a raised or a negative supply to its signal.
8. A net without a supply removes the supply of all rails behind it.

**Each pin on each reached net gets a result, not only the regulator.** The part on which a surge, a discharge, a reverse input or an open pin starts also gets one. Only a shorted part does not, because it has failed. A pin without a statement is `no_withstand` and does not pass. A signal that a powered driver feeds into a part without a supply is examined with `unpowered_max` of the rail model. If the pin is on a rail that keeps its supply, the voltage of the rail is the level.

A passive pin needs no port in the rail model. If its part has more than two pins, and the fault takes or raises a supply of the part, the pin can take current from a signal or from another rail, or give the raised voltage to a signal. The current of a load in the rail model is that of normal operation, so it does not answer this. The result `back_power` is then `missing_supply_pin`. To close it, give the pin a port in the rail model. If it has no logic levels, for example a pin of a protection array, `exclusions` can have the `component` and the `pin` with the reason.

These pins count as a supply of a part: an input of a source, a `power_in` pin with a load, each load on a rail, and each load with a stated current. A load on a signal with only `no_load` does not count. Thus the net that supplies a part must be a rail of the rail model. If a part has several supplies and loses one, the check does not examine what its other `power_in` pins feed into it. A passive input of a source, such as a switch with a separate supply for its control, is examined. The output of a source is not. The check keeps the voltage of this output, and the necessary `open` fault of the source examines its loads without it.

In a short of a signal, each output on the net gives a current and needs a `current_limit`. A short between two rails that do not feed each other is `no_effect_model`.

In a short of a rail to a return, `path_current` is for the path from the external source through the part with the `current_limit`. Each source of the rail model between this part and the short has its own result: the fault current with the nominal rating and the curve in its `current` member, without the policy.

### Necessary faults

A model that leaves out a fault must not look better than one that has it. These faults are necessary, or they need an exclusion with a reason:

| Item of the rail model | Faults |
| --- | --- |
| Each external source | `reverse_input` and `surge` with a pin of this source |
| Each regulator | `open` of a return pin of the part, and `short` between an input and an output of this source |
| Each switch or series part | `open` of an input or an output, and `short` between them |
| Each connector pin that is not on a return | `esd` with this pin |

If one part has several sources, each source needs its own faults. A regulator without a return pin needs any `open` of its input or output.

Each fitted component needs a declaration in `parts` or an exclusion.

The `out_of_scope` of the rail model can exclude a net, and no pin on this net has a port. Copperline then does not know what the pins give or take during a fault, for example an input on a divider whose part loses its supply. Each such net with two or more pins is `excluded_net` until `exclusions` has the `net` with a reason. The reason must say why no fault is a problem for the pins on the net, for example that a resistor limits the current. The reviewer must examine each pin. The digest of the exclusion covers the fitted pins on the net, so a new pin makes the review stale. It does not cover the supplies of these parts, so examine the exclusion again when a supply changes. The same applies to an exclusion for a pin. The tap of a declared `feedback` network needs no reason if only the regulator, the two resistors and parts with a `capacitance` in the circuit are on it.

If two resistors set the output of a regulator and no network names them, the result is `undeclared_network`.

## Report

| Member | Content |
| --- | --- |
| `counts` | The number of results for each state |
| `rails` | The rail model, and `ok` and `complete` of its check |
| `coverage` | What the calculation shows and what it does not. See below. |
| `compliance` | Always `not_assessed` for `emc` and `safety` |
| `results` | One item for each comparison |
| `declarations`, `rail_inputs` | The digests of the statements that the results use |
| `files` | The hash of each source file |
| `not_checked` | The limits of the check |

`coverage` separates three things:

| Member | Content |
| --- | --- |
| `demonstrated_by_calculation` | Faults for which each reached pin is inside its limits |
| `supply_lost_only` | Faults that only stop a function. No comparison was necessary. |
| `without_comparison` | Faults without a comparison and without a lost function. The results say why. |
| `failed` | Faults with a result outside its limits |
| `incomplete` | Faults with a missing statement |
| `missing_model` | All results that miss a statement, also those of the faults in `incomplete` |
| `required_physical_tests` | The test, the subject and the standard. A calculation does not replace them. A pass keeps them in the list. |

Each result has a stable `id`. The same input gives the same bytes. If two results have the same `id`, because of the identifiers in the model, the check refuses the model with `duplicate_result` and exit 2.

| `id` | Comparison |
| --- | --- |
| `ambient:<requirement>/<case>` | The ambient range of the model with that of the requirement. `ambient:requirements/<case>` is an operating case without such a requirement. |
| `voltage:<part>/<component>/<case>`, `current:...`, `power:...` | The applied value with the derated limit |
| `temperature:<part>/<component>/<case>` | The temperature with the limit less the margin |
| `tolerance:<network>/<case>` | The extreme outputs with the permitted range |
| `protection:<fault>/<protection>/<case>` and `protection:<fault>/<protection>.<net>/<case>` for each other net of the part | The pulse with the rating of the clamp, or the voltage with the range of the barrier |
| `fault:<fault>/<component>.<pin>/<case>` | The voltage during the fault with the voltage that the pin survives |
| `back_power:<fault>/<component>.<pin>/<case>` | The level of the signal with the limit of a pin without a supply |
| `short_circuit:<fault>/<component>/<case>`, `<component>.<output pin>` for a source between the limit and the short, and `<component>.<pin>` for an output on a signal | The current of the short with the current of the path |
| `scope:component/<id>`, `scope:<fault>/<component>.<pin>`, `scope:network/<component>.<pin>`, `scope:net/<net>` | An item that the model does not have or excludes |

| Member | Content |
| --- | --- |
| `value`, `limit_min` or `limit_max`, `margin` | Exact decimals with a unit. A negative margin is a failure. |
| `nominal_limit` | The rating before the curve and the policy |
| `citations` | `limit`, `curve` and `policy` with their evidence |
| `path` | The nets and parts from the start of the fault to the pin |
| `protection` | The protection that changed the voltage |
| `assumptions`, `rail_assumptions` | Statements that the result uses and does not verify |
| `blockers` | What stops the result, at most eight. `more_blockers` says that there are more. |

### Failures

| Code | Meaning |
| --- | --- |
| `above_rating` | The value is above the nominal rating of the part. |
| `above_derated_limit` | The value is below the nominal rating, but above the limit after the temperature curve and the project policy. |
| `below_rating` | The lowest value is below the rated range of the part. |
| `above_temperature_limit` | The highest calculated temperature is above the limit of the part and of the policy. |
| `below_temperature_limit` | The lowest ambient temperature is below the limit of the part. |
| `output_below_range` | The network can give less than the permitted voltage. |
| `output_above_range` | The network can give more than the permitted voltage. |
| `network_not_connected` | The circuit does not connect these resistors as the network states. |
| `ambient_range_too_small` | The ambient range of the model does not include that of the requirement. |
| `exposed` | The fault gives this pin a voltage that it does not survive. |
| `back_power` | A powered driver feeds this pin while its part has no supply. |
| `protection_overloaded` | The pulse is above the rating of the protection part. |
| `not_blocked` | The voltage is outside the range that the protection part blocks. |
| `short_circuit_current` | The current of the short is above the limit of its path. |

### Results that are not checked

| Code | Meaning |
| --- | --- |
| `rail_check` | A value of the rail check is missing. The rail reason of the blocker says why. |
| `unreviewed` | The declaration has no review. |
| `stale_review` | The declaration or its part record changed after the review. |
| `missing_evidence` | The statement has no evidence. |
| `missing_number` | The model does not state this number for the operating case. |
| `missing_bound` | The number does not have the bound that the rule needs. |
| `missing_rating` | The part record does not have the named rating with these conditions. |
| `conflicting_sources` | Two statements, or the model and the part record, give different numbers. |
| `absolute_maximum_only` | The limit is an absolute maximum, and the policy does not reduce it. It is not an operating limit. |
| `incomplete_record` | The part record is not complete. |
| `part_number_conflict` | The circuit names a different part number than the part record. |
| `missing_ambient` | The model does not state the ambient temperature. |
| `missing_policy` | The declaration does not name a derating policy for this value. |
| `missing_limit` | The declaration has no limit and no curve for this value. |
| `insufficient_thermal_data` | Neither a curve nor a thermal resistance with a temperature limit says how much loss the part permits at this ambient temperature. |
| `outside_curve` | The curve does not have the full ambient range. |
| `not_stated` | The declaration does not state this value and does not say why it is not relevant. |
| `missing_reason` | The exclusion has no reason. |
| `missing_resistance` | The declaration does not state the resistance and its tolerances. |
| `resistance_conflict` | The circuit states a different resistance than the model. |
| `unknown_net_voltage` | The rail model does not give the voltage of this net. |
| `no_withstand` | The fault reaches this pin, and the model does not say what the pin survives. |
| `different_test_standard` | The rating is for another test than the fault, or a test is not named. |
| `no_current_limit` | No stated part limits the current of this short. |
| `no_effect_model` | Copperline has no model for the effect of this fault. A person or a test must examine it. |
| `open_pin` | The pin has no net. |
| `value_overflow` | The calculation is outside the range of the integer type. |
| `undeclared_part` | The model has no stress declaration for this fitted component. |
| `undeclared_fault` | The model has no such fault for this component and does not exclude it. |
| `undeclared_network` | Two resistors set the output of this regulator, and the model has no feedback network with them. |
| `network_load` | Another part is on the tap of this network, and its current can change the output. |
| `clamp_below_supply` | The clamp voltage is inside the normal voltage range of the net, so the clamp also conducts without a fault. |
| `negative_limit` | The highest permitted value is negative. State the limit as a range with the sign of the applied value. |
| `other_source` | The part has a source of the rail model that this value does not include. State the value for all sources of the part. |
| `barrier_without_input` | This barrier blocks one direction, and the rail model does not say which pin is its input. |
| `no_ambient_requirement` | No requirement states the ambient temperature of this operating case, so the range of the model has no comparison. |
| `excluded_net` | The rail model excludes this net, so Copperline does not know what its pins can give or take during a fault. The model must exclude the net with a reason. |
| `missing_supply_pin` | The rail model does not say which supply this pin has, or what the pin takes without it, and the fault changes a supply of its part. |

### Results that do not apply

| Code | Meaning |
| --- | --- |
| `not_relevant` | The declaration says why this value is not relevant. |
| `covered_by_temperature` | The part states no power rating. The temperature result has the loss and the thermal resistance. |
| `excluded` | A reviewed exclusion says why the check does not apply. |
| `supply_lost` | The fault removes the supply of this pin, so its function stops. |
| `signal_lost` | The fault removes the signal of this pin, so its function stops. |
| `not_exposed` | The declaration says why the voltage does not stress this pin. |
| `return_net` | The fault is on a return. Copperline does not calculate the voltage rise of a return. |

### Assumptions

| Code | Meaning |
| --- | --- |
| `conditions_not_compared` | The conditions in the evidence were not compared with the operating case. |
| `short_peaks` | The value uses the continuous current. Short current peaks are not compared with the limit. |
| `thermal_board` | The thermal resistance applies to this board, its copper and its airflow. Only a measurement can show this. |
| `no_bias_current` | The input current of the pin on the tap and the leakage of the board do not change the voltage of the network. |
| `static_levels` | The fault has a constant level. Rise time, inductance and the reaction time of a protection part are not in the calculation. |
| `full_surge_current` | The full surge voltage is across the lowest stated source impedance, and one part takes the full current. |
| `converter_fails_through` | A converter above its input rating can connect its input to its output. |
| `loss_of_regulation` | A converter without its feedback or its return can give its input voltage. |
| `self_heating` | The temperature drift of the resistance uses the ambient temperature, without the heat of the resistor. |
| `converter_reverse_path` | A converter can conduct from its output to its input when the output has the higher voltage. |

## Exact values

All values are 64-bit integers with 10^12 steps for 1 V, 1 A, 1 W or 1 ohm, and 10^6 steps for 1 K. Each product and quotient rounds in the direction that makes the margin smaller. No verdict uses a floating-point number. A result outside the range is `value_overflow` and not a pass.

## Limits of the check

The check does not examine these items. `not_checked` lists them in each report.

- `compliance`: EMC, ESD, surge and safety compliance. A pass is not a test result.
- `waveforms`: Rise time, inductance, clamp overshoot, reaction time and repeated pulses.
- `return_voltage`: The voltage rise of a return, a chassis or a cable shield.
- `paths_inside_parts`: The path of a fault through a part with more than two pins that the rail model does not state as a source. The model states only what each pin survives.
- `other_voltages`: A second voltage of one part, for example drain to source beside gate to source.
- `pull_up_backfeed`: The current that a fault on a signal sends into a supply through a pull-up or through a pin.
- `upstream_dip`: The voltage of a shared supply while a short is downstream.
- `combined_faults`: Two faults at the same time, and an open or shorted protection part.
- `heat_of_neighbors`: Heat from other parts, self-heating of a network, and changes of the thermal resistance.
- `transient_stress`: Pulse power, ripple current, inrush, and safe operating areas.
- `fault_heating`: The loss and the temperature of a part during a fault that continues, for example of a regulator at its current limit.
- `lifetime`: Wear and lifetime, except for a stated aging of a resistor.
- `source_documents`: Copperline did not read the documents that the evidence names.
- `reviewers`: Copperline did not verify who wrote a review. A digest is not a signature or an approval.

These limits need a person:

- An open capacitor, clamp or other part without a load current gives `no_effect_model`. Exclude the fault with a reason, or test it.
- If one contact of a connector opens, the check treats the full supply as lost, also if other contacts are in parallel.
- In a short, only the sources of the rail model between the limit and the short have a result. An inductor, a resistor or a contact in this path needs a source in the rail model, or a person must examine it.
- A `barrier` or a `clamp` works as stated. Copperline does not calculate a transistor or a diode from its curves.

| Limit | Value |
| --- | ---: |
| Size of the model | 256 KiB |
| Declarations | 256 |
| Numbers | 1024 |
| Points of all curves | 512 |
| Names in lists | 2048 |
| Results | 3072 |

A model above a limit is refused with `limit_exceeded`. Nothing is cut.

There is no MCP tool for this check. The command gives the full report.

## Tests

| Case | Property |
| --- | --- |
| `unit_stress` | Each rule against values calculated by hand, each refusal, reviews, the arithmetic at its limits, and curves against samples at each degree |
| `installed_stress_check` | The values of [the fixture notes](../fixtures/stress/README.md), the exit statuses, unchanged input, equal bytes for equal input, and this document against the codes of the engine |
| `fuzz_replay` | The mode `stress-model`: the reader, the join, all rules and the report |
