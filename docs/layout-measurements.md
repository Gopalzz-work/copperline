# Layout measurements

Copperline measures each [layout obligation](layout-obligations.md) on the real copper of a board: the filled zones, tracks, vias, pads and copper shapes. A result has the value, its error, the limit with its source, the places on the board and a note. If the value is outside of the limit and one or more simple edits correct it, the result also has these edits.

No command uses the measurements yet. This page is for people who write tools on the engine and for reviewers.

| Question | Section |
| --- | --- |
| Which rules are measured, and how? | [Rules](#rules) |
| How do I use it? | [Use](#use) |
| When is a result not checked? | [Incomplete measurements](#incomplete-measurements) |
| What does a correction contain? | [Corrections](#corrections) |
| What happens after an edit? | [After an edit](#after-an-edit) |
| How fast is it? | [Speed](#speed) |
| When does KiCad decide? | [KiCad decides](#kicad-decides) |

## Rules

Each page says how a rule measures, how large its error is, what makes it incomplete, what a correction does, and its known limits. The comments in `engine/src/layout_obligation.h` are the definitions.

| Family | Pages |
| --- | --- |
| `decoupling` | [Decoupling capacitors](measurements/decoupling.md), [loop inductance](measurements/loop-inductance.md), [capacitor values](measurements/capacitor-values.md) |
| `switching` | [Switching converters](measurements/converters.md) |
| `oscillator` | [Oscillators](measurements/oscillators.md) |
| `matching` | [Nets with the same length](measurements/matched-lengths.md) |
| `pair` | [Differential pairs](measurements/pairs.md) |
| `impedance` | [Impedance of traces](measurements/impedance.md) |
| `return` | [Path of the return current](measurements/return-paths.md) |
| `stackup` | [Stackup](measurements/stackup.md) |
| `critical` | [Clocks, resets and sensitive inputs](measurements/critical-traces.md) |
| `current` | [Traces and vias with a large current](measurements/current.md) |
| `heat` | [Heat](measurements/heat.md) |
| `protection` | [Protection parts and filters](measurements/protection.md) |
| `isolation` | [Isolation](measurements/isolation.md) |
| `sense` | [Traces that measure a current](measurements/current-sensing.md) |
| `mechanics` | [Mechanics and test](measurements/mechanics-and-test.md) |
| `general` | [General rules](measurements/general.md) |

Some rules cannot give a `pass` with the information of today:

- `current.voltage_drop`, `current.temperature` and `heat.temperature` need the cooling of the board and the plating of the vias. Neither the board file nor the obligation has them. These rules only find a certain `fail`, and are else `not_checked`.
- `general.person_check` is for a person. No checker measures it.

### Words

- **Plane layer.** A copper layer that is mostly filled. The definition is in `layout_obligation.h`.
- **Clearance hole.** The opening that a filled zone has around a via or pin of another net. The hole around one via or pin is no gap in a plane. A slot from two or more holes that overlap is one.
- **Fan-out.** The part of a trace at a part with both nets, where the two traces must be near each other. It does not count for a distance between them.

## Use

`engine/src/measure.h` has the interface.

```c
cp_measure_init(&measure);
/* After the first opening of the board and after each change: */
ok = cp_measure_board(&measure, &index, &revision, &error);
/* For each active obligation of the set: */
cp_measure_judge(&measure, &set, item, profile, &result);
```

`CpMeasure` needs about 550 MiB, so it must be in the storage that the commands share. `CpMeasureRevision` has values that are not in the board file:

| Field | Meaning |
| --- | --- |
| `hash` | `cp_obl_board_hash` for the board and its settings. A result belongs to this hash. |
| `fills_old` | An edit changed something since KiCad filled the zones. Each measurement that reads filled copper is then incomplete. |
| `groove` | The smallest groove width of the project (`rules.min_groove_width`), for the creepage. |
| `heights` | The project setting for the height of the vias in a length (`use_height_for_length_calcs`). |

`CpMeasure.flow` is the memory for the voltage drop, about 130 MB. If it is not there, `current.voltage_drop` stays `not_checked`, and all other rules work.

## Incomplete measurements

`examined` is the number of objects that a check compared, and `skipped` the number that it could not compare. A check never gives `pass` in these cases:

- It compared nothing, or it skipped something.
- A zone of a net that it needs has no fill, or `fills_old` is set. KiCad fills all layers of a zone together. So a zone with a fill on only some of its layers is complete: other copper takes all its space on the other layers.
- A net that it needs is not completely routed, and the rule is about the route.
- An object of the obligation is not on the board, or a role that the rule needs has another kind of object.
- The copper has a part that the index cannot measure, such as a text on copper, at a place where it can have an effect.
- An array is too small for the board. The note says so.

The note names the reason in short sentences, for a person and for an AI agent.

A valid KiCad board is never refused. The copper of net ties, plated and unplated holes, teardrops, custom pads, arcs, blind vias and pads without a net is measured or named as not compared.

## Corrections

The search for a correction runs only if a value is outside of its limit. The text of a correction is JSON:

```json
{"edits":[{"edit":"move","uuid":"…","x_nm":102000000,"y_nm":98500000}]}
```

| Edit | Members |
| --- | --- |
| `move`: a part or a via to a point | `uuid`, `x_nm`, `y_nm` |
| `create` with `"type":"via"`: a via through the board | `net`, `x_nm`, `y_nm`, `size_nm`, `drill_nm` |
| `create` with `"type":"track"` | `net`, `layer`, `x_nm`, `y_nm`, `end_x_nm`, `end_y_nm`, `width_nm` |
| `set_width`: the width of a track | `uuid`, `width_nm` |
| `delete`: a track or a via | `uuid` |

- A correction has at most eight edits. Send them together and in this order, as one [batch](board-edits.md).
- The result has the value that the rule gives after these edits. The prediction uses the zone fill of now. Fill the zones again after the edits, and measure again.
- New copper and moved parts keep 0.2 mm to other copper and holes, and 0.5 mm to the board edge. They do not go into a rule area that does not permit them. The rules of the project can need more space, so run the design rules check of KiCad after the edits.
- The outline of a text on copper is not known. New copper and moved parts keep away from a square that contains the letters at each angle. Also the place of a table, a dimension or an image on copper is not known. Then nothing new goes to its layer.
- A locked part, via or track does not change.
- A move does not move the traces of a part. Route them again.
- A correction meets the limit. Two can also be a part of the way. That for the loop inductance makes the value at least 10 % smaller. That for a missing ground via makes the number of layer changes without one smaller.
- If the engine finds no such correction, the result has none.

## After an edit

`cp_measure_board` compares the objects of the new board with those of the last one. Each measurement has a list of what it read: nets, parts, areas of the board and settings. If nothing of this list changed, its answer stays valid. The caller does not need to say what an edit did.

An answer after an edit is equal to the answer of a complete new measurement. The tests compare both after each edit: the value, the error, the counts, the places and the note.

## Speed

Measured on the test board with 500 parts and 1,264 obligations, on a cloud computer that also ran other programs:

| Step | Limit | Measured |
| --- | --- | --- |
| Full check of all obligations | 1 s | 0.4 s |
| All obligations again after a move of one part, 95 % of the moves | 50 ms | 16 to 20 ms |

A larger board needs more time. The first measurement joins the copper of the ground net, and this takes some seconds on a board with ten layers and more than 1,000 parts.

## KiCad decides

If Copperline and KiCad measure the same thing, the result of KiCad is valid. A difference is a defect of Copperline. These rules need a [proof of KiCad](board-proof.md) before an approval, and they measure as KiCad 10.0.9 does:

| Rule | Check of KiCad |
| --- | --- |
| `matching.group_spread`, `matching.pair_skew` | `skew` |
| `general.trace_length` | `length` |
| `general.via_count`, `matching.via_difference` | `via_count` |
| `pair.gap` | `diff_pair_gap` |
| `pair.uncoupled_length` | `diff_pair_uncoupled` |
| `impedance.trace_width` | `track_width` |
| `critical.spacing`, `isolation.clearance` | `clearance` |
| `current.copper_width` | `connection_width` |
| `isolation.creepage` | `creepage` |
| `mechanics.courtyard_overlaps` | `courtyard_clearance` |
