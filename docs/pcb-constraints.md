# PCB constraints

`copperline check constraints` calculates the net classes, the track widths, the clearances and the creepage distances of a circuit. It is read-only and offline. It does not need KiCad.

`copperline generate constraints` does the same check, and then writes the project settings and the custom rules for KiCad 10 to a new directory. It writes nothing if one limit has a conflict or an input is missing.

**A pass means that each limit has a source and no conflict. It is not an approval, and it says nothing about a board.** The report always has `design_verified: false`. KiCad compares the board with the limits when you do its design rule check. A person or another check must close each open obligation.

```sh
copperline check constraints fixtures/constraints/nominal.constraints.json

copperline generate schematic fixtures/constraints/board.plan.json --output work/board
copperline generate constraints fixtures/constraints/nominal.constraints.json \
  --project work/board --output work/board-rules
```

## Exit status

| Exit | Meaning |
| ---: | --- |
| 0 | Each limit has a value and no conflict. `generate` wrote the files. |
| 1 | Internal or output error. |
| 2 | An input, the project or the destination is not valid. `error` gives the file, the path and the reason. |
| 3 | A limit has a conflict, or the check is not complete. `generate` wrote no file. |

## Put the rules in a project

`--project` is a directory that `copperline generate schematic` made. It is only read. `--output` is a new directory outside the project, and it gets three files:

| File | Content |
| --- | --- |
| `<project>.kicad_pro` | The project settings with the net classes, the class of each net and the limits of the process. |
| `<project>.kicad_dru` | The custom rules. |
| `copperline-constraints.json` | The report. |

Copy the first two files into the project directory, and then open the project in KiCad 10. Do this before you change the project settings. Draw the outline of a new board before the first design rule check. KiCad 10.0.8 and 10.0.9 can stop without a report if a board has creepage rules and no outline. The command refuses a project file that changed after its generation, because the new file would remove those changes. It also refuses a project that has a custom rule file.

Copperline does not merge the result with settings or rules that a person wrote.

### Generate again

Do the generation again after a change of the circuit, the rail model, the constraint model or the process profile. The project must come from the same circuit file and the same plan as the rail model. Otherwise the reason is `stale_project`. The command refuses the project with the copied files (`edited_project` or `existing_rules`), because it cannot know who changed them. Use one of these directories as `--project`:

- **The sheets are as generated:** an unchanged copy of the generated project. Keep one. `copperline generate schematic` with the same inputs makes the same project again.
- **A person changed the sheets:** a copy of the project with the changed sheets, the first `.kicad_pro` and no `.kicad_dru`.

Then replace the `.kicad_dru` file. Replace the `.kicad_pro` file also, or put the new values of the net classes into the settings by hand if KiCad has other settings that you must keep.

## Sources

The constraint model names a [rail model](rail-check.md) and a process profile. All paths are relative and stay in the directory of the model.

| Fact | Source |
| --- | --- |
| Nets and pins | Circuit JSON, through the rail model |
| Current of a rail and of a return, and voltage of a rail | The [rail check](rail-check.md) |
| Net classes, temperature rise, length, voltage drop, methods, distances and obligations | Constraint model |
| Copper, process limits and price preferences | Process profile |

The electrical limits and the limits of the process are in different files, because different persons are responsible for them. The report keeps them apart: `electrical_minimum`, `process_minimum`, `maximum` and `preferred`.

A current of the rail check is used only if its result passed. A voltage is used only if the rail check calculated it without a missing input. Otherwise the limit is `rail_not_verified`. Other failures of the rail check do not stop the constraints. `rail_check` in the report gives its complete state.

## Constraint model

The model is JSON with the schema `copperline.constraint-model.v1`. See [the example](../fixtures/constraints). An unknown member, a repeated name and an unknown net, component, pin or requirement are errors.

| Member | Content |
| --- | --- |
| `schema`, `rails`, `profile` | The schema and the two paths. |
| `environment` | `condition` (a text), `clearance_table`, `creepage` and `ambient`. |
| `classes` | The net classes. |
| `width_methods` | One method for the outer layers and one for the inner layers. |
| `spacing_tables` | Tables of distances. |
| `obligations` | What the layout must also satisfy. |

Each item has `evidence`, which names the document, the page or the calculation, and a [review](#reviews). Each number has its own `evidence`. The text `TBD`, `?` or an empty text is no evidence.

### Environment

`creepage` has one of two members. `table` names a table. `not_applicable` gives the reason why no creepage distance applies. A model without one of them is an error, because clearance alone does not answer the question. `condition` describes the coating, the pollution and the altitude. A table applies only if its `condition` is the same text.

### Classes

| Member | Content |
| --- | --- |
| `id` | The name of the class in KiCad: letters, digits, `-` and `_`, at most 31 characters. `Default` is reserved. Names that differ only in the case of the letters are equal. |
| `role` | The role of the nets in the circuit, for example `power`, `return`, `signal` or `pair`. |
| `nets` | The names of the nets in the circuit. A net is in one class only. |
| `layers` | `outer`, `inner` or both. |
| `current` | For a net that is not a rail or a return. It must be absent if all nets of the class are rails or returns. |
| `voltage` | `min` and `max`. For a net that is not a rail or a return, the range to its return. For a return of a board with [more than one return](#more-than-one-return), the range of the return to the common 0 V. |
| `voltage_reference` | The return that `voltage` of the signals is relative to. It is necessary on a board with more than one return. |
| `temperature_rise` | `max` in K. |
| `length` | `max`, the longest path. |
| `voltage_drop` | `max`, or `not_applicable` with a reason. |
| `width`, `clearance` | Optional `max`, a hard bound, and `preferred`, the default of the router. The `max` of `clearance` has no KiCad rule. It only shows a conflict with the minimum. |

A net without a class gives `unclassified_net`. In KiCad it is in the class `Default`, and a rule reports its tracks, vias and zones.

### More than one return

One return is the 0 V of the board, and its class has no `voltage`.

**Returns that are connected on the board are one return.** Declare them as one return of the [rail model](rail-check.md) with the member `joined`, also if a net tie, a resistor or a ferrite bead connects them. The current of one side goes through the connection to the other side, and only then the check includes it in the width. Two returns with 0 V between them give `connected_returns`.

Declare a second return only if it is isolated, for example on the other side of an isolated converter. The check then does not assume that both have the same voltage:

- The class of each return states `voltage`, the range of this return to a common 0 V. For the barrier of a converter this is its working voltage. The return that is the common 0 V states 0 V with the evidence.
- The class of each signal states `voltage_reference`.
- A class cannot have a return and a signal.

The difference of two nets with the same return does not include the voltage of the return. The difference of two nets with different returns includes both. Without a voltage or a reference, such a pair is `missing_voltage` or `missing_reference`.

A clearance and a creepage distance from a table are not a proof of the insulation. The applicable safety standard and a person decide that.

### Width methods

A method states a formula of the form

`current = factor × rise^rise_exponent × area^area_exponent`

with the current in A, the rise in K and the area in `area_unit` (`mil2` or `mm2`). `valid` gives the largest current, the range of the rise and the largest width. A value outside this range is `outside_method_range`. It is never extrapolated.

Copperline contains no formula and no table of distances of its own. The standard, the edition and the applicable range are engineering decisions. Put them in `evidence`, and let a person review them.

### Tables of distances

Each row has `up_to`, a voltage, and `distance`. The first row that covers the voltage difference applies. A difference above the last row is `outside_table`. The rows must be in order. There is no interpolation.

### Obligations

| `kind` | Necessary members |
| --- | --- |
| `placement` | `pins` with two or more pins |
| `feedback` | `pins`, and `away_from` with one or more nets |
| `return_path` | `nets` and `reference`, a return of the rail model |
| `pair` | `nets` with two nets |
| `via` | `nets` |
| `test_access` | `nets` or `pins` |

- `statement` is the requirement in words. `verification` is `checker`, `human_review` or `bench_test`, and `verifier` names who or what does it. `requirement` can name a requirement of the requirements file. `cases` can name the operating cases of the rail model that the obligation is for. Without it the obligation is for all of them.
- `limits` can have `distance`, `track_length`, `skew` and `via_count`. Without a number the obligation has no number. Copperline does not calculate a distance from words such as "near".
- `track_length`, `skew` and `via_count` get a KiCad rule. `distance` does not, because no KiCad rule measures the distance between two pins. The report gives `kicad_rule: null` for it.
- An obligation is always `not_checked` with the stage `board`. `open_obligations` counts them. A KiCad rule for one of its limits does not close it.

## Process profile

The profile is JSON with the schema `copperline.process-profile.v1`.

| Member | Content |
| --- | --- |
| `process`, `revision` | The name and the revision of the process. A new revision makes each review of the profile stale. |
| `copper` | `resistivity_nohm_m`, `coefficient_per_k` and `reference_degc`. |
| `layers` | `thickness_min` for `outer` and `inner`: the least finished thickness. |
| `limits` | `min` for the eight limits below. `track_width`, `hole_size` and `via_diameter` can have `max`. |
| `price_preferences` | `value` for `track_width`, `clearance`, `hole_size` and `via_diameter`. |

The limits are `track_width`, `clearance`, `hole_size`, `via_diameter`, `annular_width`, `hole_to_hole`, `hole_clearance` and `edge_clearance`. All are necessary for a complete check.

A price preference has an effect on the defaults of the router only. It never makes a limit. If a class needs more, the class has priority. A preference outside the limits of the process is a failure.

## Calculation

All values are integers of 1 nm. Each rounding makes a minimum larger.

### Width

The minimum is the largest of three values:

1. **Temperature rise.** The method gives the area for the current and the rise. The width is the area divided by the least thickness.
2. **Voltage drop.** `width = current × resistivity × length / (thickness × drop)`. The resistivity is that at the ambient temperature plus the permitted rise.
3. **Process.** The limit `track_width`.

The current of a rail is the largest demand of all operating cases and of the modes continuous, startup and peak.

The current of a return is the sum of two parts, for the same case and mode:

- The current that comes into the return from outside, as the rail check gives it.
- The output current of each switching converter that has its input and its output on this return. A converter that lowers the voltage supplies more current than it takes. That current flows in the return between the load and the converter.

This sum is not less than the current in any part of the return. It can be more than necessary.

Each net of a class must have enough width for the largest current of the class.

### Clearance and creepage

Each net has a voltage range. It always includes 0 V, because each net can be without power. The voltage difference of two classes is the largest difference between a net of the one class and a net of the other. Two nets of one class are also a pair.

The clearance is the larger of the table and the process limit. The creepage distance comes from its table only. A class with one net has no pair, so its clearance to itself is that of the process.

`max` of `clearance` in either class is an upper bound for the pair.

### Bounds

| Situation | Result |
| --- | --- |
| The minimum is above the upper bound | `conflicting_bounds` |
| `preferred` is below the minimum | `preferred_below_minimum` |
| `preferred` is above the upper bound | `preferred_above_maximum` |

Copperline does not change a bound to remove a conflict.

## KiCad rules

Each result has `verification`, which gives the name of its KiCad rule. The design rule check of KiCad shows the same name.

| Rule | Limit |
| --- | --- |
| `copperline process <limit>` | A limit of the process for all objects |
| `copperline no net class` | No track, via or zone in the class `Default` |
| `copperline width <class> <layer>` | Minimum, default and maximum width |
| `copperline no routing <class> <layer>` | No track, no zone and no copper shape on a layer that the class does not use |
| `copperline clearance <class> <class>` | A clearance above that of the process |
| `copperline creepage <class> <class>` | The creepage distance |
| `copperline track_length <obligation>`, `skew`, `via_count` | The limits of an obligation |

A track below the minimum is an error. A track between the minimum and the default is not an error, because the default is only for the router.

These properties of KiCad 10 give the form of the files:

- The last rule that applies to an object has priority. Thus a general rule is before a specific one, and of two length limits for one net the smaller one is last. Rules that you add later can hide these rules.
- A custom rule hides the clearance of the net class. The net classes give only defaults. All limits are rules.
- A pad or a footprint can have its own clearance. KiCad then uses that value in place of the clearance rule, and it shows no violation. The creepage rule still applies. Some footprints of the KiCad libraries have such a value. Examine the clearance of each selected footprint.
- One error in the file disables rules without a message. An error of the form disables all of them, and an incorrect condition can disable a part of them. Do a design rule check on a board with a known violation after each manual change.
- The class of a net comes from a pattern of its name. The pattern has an escape for each special character, so it applies to one name.
- A rule for one net (`track_length`, `skew`, `via_count`) compares names without the case of the letters, and `*` and `?` are wildcards. The command refuses names that are not clear there.

Copperline finds the KiCad name of a net from the labels of the sheets and compares the pins with the circuit. It refuses a part whose mark for "not fitted" in the sheet does not agree with the plan. It does not examine this mark of a complete sheet, or the mark for "not on the board". It refuses a label with a field, because the field `Netclass` gives the net a second class, and the limits of that class can have priority. KiCad accepts the name of this field in each of its languages, so only the field `Intersheetrefs` is permitted. It refuses a child sheet with a field other than one `Sheetname` and one `Sheetfile`, because KiCad can then load another file. It refuses a sheet with a comment line, because KiCad does not read that line. It also refuses a net that the sheets divide or join, a net without one clear label, and a name with a quotation mark, a backslash, `${`, `@{` or a word in brackets such as `{lt}`. KiCad replaces these words and variables, and an incomplete variable disables all rules.

## Reviews

```json
"review": {"reviewer": "R. Example", "date": "2026-07-31", "digest": "fnv1a64:e16e449a94c24d7a"}
```

1. Write the item without `review` and do the check. The report gives the digest of each item in `declarations`, with `review: "missing"`.
2. A person examines the item and its evidence.
3. That person adds the name, the date and the digest.

The digest covers all members of the item without `review`. For an item of the profile it also covers the process and its revision. After a change the review is `stale`, and each result that uses the item is `not_checked`. An agent must not write a review for a person. A digest is not a signature, and Copperline does not verify who wrote the review.

## Report

The report has the schema `copperline.constraints.v1`.

| Member | Content |
| --- | --- |
| `ok`, `complete`, `changed`, `counts` | The state of the check. `changed` is `true` after `generate` wrote the files. |
| `cases` | The operating cases of the rail model. The limits are for these cases only. |
| `results` | One item for each limit, each preference and the default via. |
| `classes` | The layers and the router defaults of each class. |
| `nets` | The class, the pins and the KiCad name of each net. |
| `obligations` | The open obligations. |
| `reasons`, `assumptions` | One explanation for each word in the results. |
| `declarations` | The review state and the digest of each item. |
| `sources`, `files` | The hash of each input and each output. |
| `not_checked` | What the check does not examine. |

A result has these members:

- `minimum`, `limited_by`, `electrical_minimum`, `process_minimum`, `maximum` and `preferred`, all in mm.
- `current` or `voltage_difference`, `limiting_nets`, and `rail_result`, the result of the rail check that gives the current.
- `method`, `severity` and `verification`.
- `assumptions`, `blockers`, `inputs` and `digest`. `inputs` names each item that the result used. `digest` changes only if one of these items, its review or a used value of the rail check changes. After a change of the profile, compare the digests to find the affected results. A price preference has an effect on `router_defaults` only, so it changes the digest of its own result and not that of a width or a clearance.

### Codes of a failure

| Code | Meaning |
| --- | --- |
| `conflicting_bounds` | The minimum is above the upper bound. |
| `preferred_below_minimum` | The preferred value of the class is not sufficient. |
| `preferred_above_maximum` | The preferred value is above the upper bound. |
| `preference_outside_process` | A price preference is outside the limits of the process. |
| `via_conflict` | The preferred via diameter is less than the hole and two annular rings. |

### Codes of a missing input

| Code | Meaning |
| --- | --- |
| `unreviewed` | The item has no complete review. |
| `stale_review` | The item or the process revision changed after the review. |
| `missing_evidence` | The item or the number has no evidence. |
| `unclassified_net` | No class has this net. |
| `rail_not_verified` | The rail check has no passed result for this value. |
| `missing_current` | The class of a signal has no current. |
| `missing_voltage` | The class of a signal, or of a return on a board with more returns, does not have both ends of the voltage. |
| `missing_reference` | The board has more than one return, and the class of a signal does not name its return. |
| `connected_returns` | Two returns have 0 V between them. Make them one return with `joined`. |
| `missing_temperature_rise` | The class has no temperature rise. |
| `missing_length` | The class has a voltage drop but no length. |
| `missing_voltage_drop` | The class has no voltage drop and no reason. |
| `missing_ambient` | The environment has no highest ambient temperature. |
| `missing_method` | No method applies to the layer. |
| `outside_method_range` | The current, the rise or the width is outside the range of the method. |
| `missing_thickness` | The profile has no thickness for the layer. |
| `missing_table` | The environment names no table. |
| `other_condition` | The table is for another condition. |
| `outside_table` | The voltage difference is above the last row. |
| `missing_process_limit` | The profile does not have this limit. |
| `value_overflow` | The result is above 1 m or outside the number range. |

### Assumptions

| Code | Meaning |
| --- | --- |
| `one_track` | One track takes the full current of the net. |
| `largest_current` | The largest of the continuous, startup and peak currents flows all the time. The pulses of a switching converter are not in it. |
| `stated_length` | The path is not longer than `length`. |
| `own_drop_budget` | The voltage drop is for this conductor only. The return has its own. |
| `return_at_zero` | All nets of one return have the same voltage. |
| `independent_voltages` | Each net can be at 0 V or at an end of its range, independently of the others. |
| `stated_condition` | The board stays in the stated condition. |
| `creepage_not_applicable` | No creepage distance applies, as stated. |
| `voltage_drop_not_applicable` | No voltage drop budget applies, as stated. |
| `isolated_returns` | No conductor or part connects the returns to each other. |
| `converter_current` | The output current of each switching converter flows in its return, in addition to the current from the supply. |

## Limits

- No board is examined. The width of zones, necks and thermal spokes, the number of vias that share a current, the routed length and the temperature of the board need another check. `not_checked` lists them.
- Copperline reads the sheets with its own reader. After a person or a program changes a sheet outside KiCad, compare the classes in the netlist of KiCad with `nets`.
- The rail check gives the demand. A short circuit, a current limit, surge and ringing are not in it.
- A net class has one default width for all layers. It is the larger default of its layers.
- **Fill all zones again before each design rule check, and after each new rule file.** KiCad examines the stored fill. It does not report the clearance between the fills of two zones, not even below the limit of the process. A creepage rule reports it. In KiCad use *Fill All Zones*, or use `kicad-cli pcb drc --refill-zones --save-board`.
- The rules find a violation only when KiCad does the design rule check. KiCad shows no violation for a net that has no copper.
- `copperline no net class` applies to tracks, vias and zones. It does not apply to pads.
- A pad without a net, or with a net that KiCad gives to an unused pin, has no class. Only the limits of the process apply to its distances. Near a net with a high voltage, examine these pads. A pad without a net can also make a creepage path shorter.
- A clearance of a pad or a footprint hides the clearance rule. Look for such values before you trust a check without violations.
- Copper lines, shapes and text that are not tracks have no minimum width. Without a net they have no class. Only the clearance of the process applies to them, and KiCad does not include them in a creepage path. Two short gaps with such a shape between them can be less than the necessary distance.
- KiCad finds no creepage violation between copper on one side of the board and copper on the other side, around an edge or through a slot. Measure this path at each isolation barrier.
- KiCad adds the way around each slot to a creepage path. A standard can require a least width of a slot, and a narrower slot does not count there. Examine the width of each slot that a barrier needs.
- The stated current and voltage of a signal are not compared with the circuit. Examine them again after a change of the circuit.
- The values and part numbers in the sheets, and the variants of a design, are not compared with the circuit.
- A switching converter has current pulses at its input and output. The widths come from the stated currents, and the heating effect of the pulses can be larger. Examine the conductors between the converter and its capacitors, and use a calculation or a measurement of the RMS current there.
- Copperline does not know which obligations are missing. An empty list gives no message.
- The current of a return does not include a current that comes in through a signal or from another board.
- A `skew` limit of two obligations cannot share a net.
- The limits of the input are 16 classes, 8 tables with 128 rows in total, 128 obligations and 256 reviewed items.
