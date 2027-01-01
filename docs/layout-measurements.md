# Layout measurements

Copperline measures each [layout obligation](layout-obligations.md) on the real copper of a board: the filled zones, tracks, vias, pads and copper shapes. A result has the value, its error, the limit with its source, the places on the board and a note. If the value is outside of the limit and one or more simple edits correct it, the result also has these edits.

No command uses the measurements yet. This page is for people who write tools on the engine and for reviewers.

| Question | Section |
| --- | --- |
| Which rules are measured, and how? | [Rules](#rules) |
| How do I use it? | [Use](#use) |
| When is a value proven? | [Proven values](#proven-values) |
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
- **Clearance hole.** The opening that a filled zone has around one via or one pad of another net. It is no gap in a plane, and it makes no neck. All rules use this one definition (`cp_measure_look_into`), and it has five parts:
  1. *What belongs to the plane.* The check looks at the holes in the filled zones of the plane net. A via, a pad or a trace of this net in the hole is no object and no gap. It only makes the hole smaller or divides it, and all parts belong to the one hole. An example is the ring of a ground via beside a signal via. Part 4 has one exception. An opening that is not in a hole of the filled zones, because a trace of the plane closes it at the edge of the zone, is a hole for itself. An opening in which no circle with a diameter of 0.4 µm has a place is no opening: two edges touch there, and their distance is only the error of the calculation.
  2. *The object.* It is one via or one pad of another net, or one unplated hole. Other copper that is completely beneath the object (with 0.05 mm of tolerance) adds nothing: the disc of a zone with a lower priority beneath the ring of a via, a via in its pad, or the second pad of a pin at the same place.
  3. *One hole.* It has exactly one object. All other copper of other nets in it is an island: a trace, a part of a zone, a drawing or a loose piece. An opening with an island is a gap. The edge of the zone is about as far from the object on all sides: the smallest distance is at least 0.6 times the largest one. Copper of the plane that is nearer than the edge of the zone does not count for this. No two points of the hole are more than 4 mm from each other.
  4. *A row of holes.* Holes that overlap are one opening with two or more objects. This is a gap, because the plane is cut there. Holes with filled copper between them are no gap, also if the copper is narrow. The same is true if a trace, a via or a pad of the plane net separates holes that overlap, for example a ground trace between two signal vias: each part with exactly one object is then a hole for itself. Part 3 must be true for it, and only the sides at the filled zones count for the smallest distance. A trace that does not reach the filled copper on both sides separates nothing. Exception: the holes of the two nets of a pair, for this pair.
  5. *Thermal relief.* The opening around one pad or via of the plane net is no gap at any size, if no place of it is farther from the pad than 1.5 times the gap of the relief in the board file, or if it goes around the pad or via with about the same width on all sides, at most 1.5 mm. An opening on one side of a via, such as a hole of a hatched zone, is no relief. Reliefs that overlap are a gap. If the relief of a pad overlaps with the hole of the next pin, all openings around this pad are a gap, also on the side away from the next pin: the spokes only divide the one hole (part 1), and these parts have no object (part 4). For the impedance, the openings of a relief count in the sum of the openings beneath the trace.

  The definitions in `layout_obligation.h` have no limit for the size, so the limit of 4 mm is stricter. The maintainer decided on 2026-12-27 that it stays. It comes from the largest usual hole: the round pin of a terminal block with a pitch of 5.08 mm has a pad of 3 mm with a clearance of 0.5 mm. A square pin of 3 mm with the same clearance has a hole with a diagonal of 5.2 mm, so it is a gap. The maintainer did not decide the factor of 0.6, the unplated holes, parts 1 and 2, the traces that separate holes in part 4, and the two rules for reliefs that overlap. They are readings of this check.
- **Copper of a plane.** Only copper that is connected to a filled zone on the same layer. Other copper of this net belongs to the opening around it. So a pad or a via of the plane in its own clearance hole is no gap, also without spokes. A track, a drawing or the ring of a via in a slot is no plane. All rules use this one definition (`cp_measure_plane_at`).
- **Fill beneath a ring.** A filled area that is completely beneath rings and pads of its net (with 0.05 mm of tolerance) adds no copper, so it is no area of a plane. KiCad makes such a disc beneath each via of a zone if the zone of another net around the via has a higher priority. A net with only such discs on a layer has no plane there. So `decoupling.own_ground_via`, `protection.ground_via_distance` and `protection.trace_width` give the same result as without this zone, and `return.ground_splits` does not count the disc as a part of the ground. This is a reading of this check, and the maintainer did not decide it.
- **Not fitted.** A part with the attribute `dnp`. See [Parts that are not fitted](#parts-that-are-not-fitted).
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

`CpMeasure` needs about 740 MiB, so it must be in the storage that the commands share. `CpMeasureRevision` has values that are not in the board file:

| Field | Meaning |
| --- | --- |
| `hash` | `cp_obl_board_hash` for the board and its settings. A result belongs to this hash. |
| `filled` | The statement that KiCad filled all zones of exactly this board: the `hash` of the board after the fill. Keep it and give it again with each later hash. Each edit changes `hash`, so it removes the statement. 0 is no statement. See [the fills of the zones](#the-fills-of-the-zones). |
| `groove` | The smallest groove width of the project (`rules.min_groove_width`), for the creepage. |
| `heights` | The project setting for the height of the vias in a length (`use_height_for_length_calcs`). |

`CpMeasure.flow` is the memory for the voltage drop, about 150 MB. If it is not there, `current.voltage_drop` stays `not_checked`, and all other rules work.

## Proven values

The engine gives a result only if its conditions for the value are true. Each page of a family has the section "Proven values" with one line for each rule: the copper, the objects and the texts for which the value is proven. If a condition is not true, the check is `not_checked`. This is true for a `pass` and for a `fail`. The section [Tests](#tests-of-the-conditions) says how this was tested. A test on some boards does not prove it for each possible board.

These conditions apply to all rules, and the pages do not say them again:

1. **The result is the same for each possible form of the unknown copper.** Each measurement keeps a list of all nets, parts and areas that it read. `measure_proof.c` compares this list with the objects of the board that have copper without a known shape:

   | Object | What can be different |
   | --- | --- |
   | A counterbore or a countersink | Up to 3 mm from its pad, the copper of all nets on all layers of this hole can be less. |
   | A hatched drawing | There can be more copper of this net. |
   | A text, a barcode, a table, a dimension or an image on copper | There can be more copper without a net. |

   One table in this file has a row for each of the 72 rules. The row says which of these objects cannot have an effect on the rule, or that the rule itself looks for them at the correct place. It also says in which direction more copper and less copper can change the value. If such an object has an effect, there is no `pass`. If it can move the value from outside of the limit to inside, there is also no value and no `fail`. If it can only make the value worse, a `fail` stays. A new rule without a row does not compile.
2. **Copper of a net or a plane has an effect at each distance.** A rule follows its nets, and a plane, as far as they go: a connection far away can decide if copper near a trace belongs to the plane. So an unknown object of such a net also counts far away, and the note says this. A rule that compares distances only reads the area as far as its result. A rule that measures a trace uses **all copper of its net**, also if the obligation names only a pin, a via or a track: `critical.spacing`, `pair.spacing`, `impedance`, `return.plane_crossings` and `switching.feedback_distance`. The oscillator rules use all pads of the part of a pin. There are four exceptions, because the value cannot change:
   - The ground net of an obligation counts only in a rule that reads its copper. For example, a hatched drawing of the ground net has no effect on the width of a trace of another net (`impedance.trace_width`, `pair.width`, `current.copper_width`) or on the number of its vias. But it has an effect on `protection.trace_width`, because this rule also measures the copper from the ground pad to the plane.
   - The rules that count vias (`general.via_count`, `matching.via_difference`, `pair.unpaired_vias`) only use the vias of a completely routed net. More copper is no via. A counterbore has an effect, because it can divide the net.
   - `current.temperature` and `heat.temperature` only compare the temperature of the air.
   - A rule that only asks which layers are plane layers compares the size of the unknown copper. The answer is not known if all counterbores together can cut a plane layer below its limit. It is also not known if two zones of one net with the same priority can have so much common copper: KiCad reports such zones, but the board can have them.
3. **Each step is complete.** The same table names the steps that a rule needs, such as "the net is completely routed", "the edge of the board is closed" or "each part of the trace has a known reference plane". A step is complete only after its last object, and only if each object gave a result. If a step is not complete, the check is incomplete.
4. **A `fail` needs a proven fault.** An incomplete check fails only if the value that is known is already outside of the limit, and if the unknown objects cannot correct it. The same is true for a check that fails because something is absent, such as the ground via of a capacitor: if a counterbore or a hatched drawing can hide it or its way, the check is `not_checked`. An array that is too small, or an object that is not clear, gives no count and no `fail`.
5. **The board has an edge.** If the lines on `Edge.Cuts` are not closed, or if most of the pads are outside of them, the board has no edge. A board on which only a cutout is drawn is an example. A board with most of its parts still beside it is another one: place the parts first. Distances to the edge then have no value, and the plane layers are not known.

### The fills of the zones

Only KiCad knows the copper of a zone. A new fill can change copper at each distance: KiCad deletes parts of a zone that connect to no pad, and a zone on another layer or a via can connect them again. A via or a pad can also get its ring on a layer from a fill. The file does not show if a fill is current, and a zone without a fill can be a zone that nobody filled, or a zone that has no space. So the engine does not guess. The caller states it.

**With the statement** (`CpMeasureRevision.filled`), the filled copper of the file is the copper of the board, and a zone without a fill has no copper. All rules use their full logic.

**Without the statement**, each rule that can depend on filled copper is `not_checked`. The note says: "Fill all zones in KiCad, then measure again." This is one decision in the common code, and no rule has a part of it. A board needs no statement if it has no zone and no rule area without copper pour on a copper layer. Exception: after somebody deleted the last zone, a via or a pad with "remove unused layers" can still have the ring that this zone gave it (`zone_layer_connections`). The next fill removes it, so the board needs the statement.

The rule still calculates with the copper that the file has now. This value is only an **estimate**. It has its own member `estimate` in the result, never `measured`, and it has no error. No other part of the reply comes from a fill: the reason is `old_fills`, a limit in plane heights has no value in mm, and there is no number of objects, no place and no correction. A "fit" is only there if it comes from the size of the board, which no fill changes: for example, a distance of `pair.spacing` that is larger than the board. An estimate is never a `pass` or a `fail`, completes no step and is no proof. Nobody knows how far it is from the correct value. If the rule has no value, there is no estimate.

The [specification of phase 2](specs/2026-12-22-phase-2-pcb.md) says that each edit returns its effect ("Rules for every operation", item 2) and that the engine examines clearance, connections, courtyards and each affected obligation after each edit ("Prove", item 1): after an edit, a rule that does not depend on fills gives its result at once, each other rule gives its estimate as the effect, and its result comes with the next measurement after KiCad filled the zones.

These rules do not depend on fills. One table in `measure_proof.c` has the reason for each of them, and each other rule needs the statement:

| Rules | Why a fill has no effect |
| --- | --- |
| `decoupling.value_ratio` | It uses only the values and the nets of parts. |
| `current.temperature`, `heat.temperature` | They use only the inputs of the obligation. |
| `heat.sensitive_distance`, `oscillator.other_side`, `mechanics.courtyard_overlaps`, `mechanics.height`, `mechanics.lock_offset`, `mechanics.polarity` | They use only the outlines, the sides, the heights and the marks of parts. The outline of a part has the copper of its pads: see the next row. |
| `decoupling.pin_distance`, `decoupling.value_order`, `oscillator.chip_distance` | They use only the pads of parts. |

A zone can give copper to a pad with "remove unused layers". So the rules of the last two rows need the statement too if a pad of the board can lose its copper on a layer: without copper on the outer layers, or with another copper on an inner layer.

The distance to the edge of the board and the width of a trace are not in this table: the copper of a zone is also copper of the net, and the ring of a via can be the nearest copper.

### Parts that are not fitted

This is about a part with the attribute `dnp`. Only the default state of this attribute counts: the engine does not read the variants of a KiCad project.

The result is that of the board **without the part, but with its pads as copper of their nets**. So its pads are no load, no end of a current, no user of a via and no partner. No way goes through the part, and it has no body, no courtyard and no height. A net is completely routed without a connection to its pads.

| Rules | The obligation names the part | Another part that is not fitted |
| --- | --- | --- |
| `decoupling` | `not_checked` | It uses no via, so the via beside it can belong to the next capacitor. Its plated hole is a via. |
| `switching` | `not_checked` | A capacitor in parallel is no part of the loop. |
| `oscillator` | `not_checked` | It is no connector, no resistor in series and no second pin of a net. |
| `matching`, `pair`, `impedance` | Measured | Only its copper counts. As in KiCad, the length to its die also counts. |
| `return`, `stackup`, `critical` | Measured | Only its copper counts. |
| `current` | `not_checked` | It is no load, so no current goes to its pads. No current goes through it to the next net. |
| `heat` | `not_checked` | Only its copper counts. |
| `protection` | `not_checked` | It is no connector, no circuit and no part in series. |
| `isolation` | Measured | It does not connect the two sides. A pad without a net is only metal. |
| `sense` | `not_checked` | It is no load of the line. No way goes through a resistor. |
| `mechanics.height`, `mechanics.courtyard_overlaps`, `mechanics.polarity`, `mechanics.lock_offset` | `not_checked` | It has no body. |
| `mechanics.test_access` | Measured | It covers nothing. |
| `general.distance` | `not_checked` | Only its copper counts. |
| `general.trace_length`, `general.via_count` | Measured | Only its copper counts. |

"Names" is a subject, a part that the subject serves, or a part to stay away from. The reference of the part has no effect: a protection part `U5` is the same as `D1`. "Measured" is for rules about the copper of a net or of a barrier. The part only names this copper, and the copper is there without the part. The note then says that the part is not fitted.

The maintainer decided two points on 2026-12-27: a rule about a part that is not fitted is `not_checked`, and a capacitor that is not fitted owns no ground via. The reviewers accept the other rules of this section, but they are no decisions of the maintainer.

**An obligation with more parts.** If each object has a value of its own, and the result is the worst one, the other parts are still measured. The check never passes then, but a fault of another part stays a `fail`. These rules are: `decoupling.pin_distance`, `decoupling.own_ground_via`, `decoupling.thin_connection`, `decoupling.loop_inductance`, `oscillator.chip_distance`, `oscillator.other_side`, `oscillator.board_edge_distance`, `oscillator.connector_distance`, `protection.ground_via_distance`, `current.temperature`, `general.distance`, all rules of `heat`, and all rules of `mechanics` without `mechanics.lock_offset`. If all parts of a role are not fitted, there is no value. For the other rules, a part has an effect on the value of another one, so the complete check is `not_checked` without a value.

**A part in series.** An obligation about a current can name two ends with a part between them, such as a fuse. If this part is not fitted and no other way of fitted parts connects the two ends, the check is `not_checked`, and the note names the part and the two ends. The way can go through nets that the obligation does not name, if each part on such a net has at most two nets, as in a chain of resistors. It does not go through a capacitor, through a part that is an end of the current, or through the ground net. A net with the name of a ground is a ground net here, also if the obligation does not name it.

Some rules are different from the board without the part:

- **The pads stay pads.** A trace ends at them, copper that connects only to them is not unconnected (`return.unconnected_copper`), and they are targets of the test equipment. The reason is that they are pads in the board file and in KiCad.
- **The fan-out stays** at its pads for `critical.spacing`, `pair.spacing`, `oscillator.signal_distance` and `switching.feedback_distance`. The traces go to these pads in the same way.
- **The kind of a net stays.** A supply pin or a capacitor that is not fitted still shows that its net is a supply. If not, the supply of an optional part becomes a signal, and the rules for signals give a wrong `fail`.
- **A correction keeps the place free.** No fix moves a part to the place of a part that is not fitted, because somebody can fit it later.

### Tests of the conditions

The tests compare each of the 72 rules on random boards. They also count the definite results: with each kind of unknown copper that does not cut a plane of the rule, each rule must have a possible `pass` on some boards, and a possible `fail` if the unknown copper can only make the value worse. The exceptions are in the test with the reason. So a rule that is too careful is found too. The page of the [regression properties](agents/regression-properties/measure.md) has the details:

- The zones of a random board have the fills of KiCad, no fills, random copper at random places, or they are gone. A rule that does not depend on fills must have the same answer on each of them, with and without the statement. Each other rule must be `not_checked` without the statement, without a measured value, and its estimate must be the value that the same copper gives with the statement. Each rule must have such a value on some boards.
- Boards on which KiCad filled only some zones, or with a new object after the fill, from the reviews: an island far from the empty zone, the ring of a via, a plane in two parts, a drawing beneath a trace and a new rule area.
- Boards that KiCad filled (`unit_measure_fixtures`, `fixtures/measure`), with values from a second program: twelve footprints of its library with a thermal pad, and planes with 16 kinds of openings beneath traces, crystals and feedback traces.
- Usual boards with an answer from their design (`unit_measure_usual`): a charger beside a fuse, a resistor pack and a choke in two lines, fuses in parallel, a thermal pad with an equal pad on the other side, resistors in parallel in a sense line, texts on copper in a barrier, a pin header without a courtyard, limits in plane heights, and discs of a ground zone beneath vias.
- Circuits with one way and with more ways from a connector to its protection part (`unit_measure_ways`), pads on the edge of straight and round traces with any width and direction (`unit_measure_touch`), and boards on which one limit of the definition of a neck decides alone (`unit_measure_necks`).
- All rules run in several random orders. Each answer must be equal to that of a new measurement that runs only this rule.
- A counterbore, a text or a hatched drawing comes to a random place, or a track goes away. The result must be equal to that of the known board, or `not_checked`.
- The objects of the file have another order. The result must be equal.
- Copper comes to a place far from the objects. The result must be equal.
- A part is not fitted. The result must be equal to that of two other boards, with the exceptions above: on one board the pads are copper shapes and vias, and on the other one the part and its pads are gone.
- Net ties of the KiCad library, and parts in series at random places.
- About 230 boards with a result that a person calculated from the definition, at least eleven for each family.

For some rules, a change can have no effect on the true value. The tests have a list of these rules with the reason. The test fails if another rule never had an effect.

## Incomplete measurements

`examined` is the number of objects that a check compared, and `skipped` the number that it could not compare. Each object that the obligation names must be in one of the two numbers. If a rule does not use an object, the engine counts it as skipped after the rule, and the note names it. An object that a rule finds itself and cannot use, such as a chip that is one too many for its list, also counts as skipped. An object that only gives context, such as the ground net, does not count.

A check never gives `pass` in these cases:

- It compared nothing, or it skipped something.
- It depends on filled copper, and nobody stated that KiCad filled all zones of this board. See [the fills of the zones](#the-fills-of-the-zones). KiCad fills all layers of a zone together. So a zone with a fill on only some of its layers is complete: other copper takes all its space on the other layers.
- A net that it needs is not completely routed, and the rule is about the route.
- An object of the obligation is not on the board, or a role that the rule needs has another kind of object.
- A part that the obligation names is not fitted, and the rule is not only about copper. See [Parts that are not fitted](#parts-that-are-not-fitted).
- The copper has a part that the index cannot measure, such as a text on copper or a counterbore, at a place where it can have an effect. See [Proven values](#proven-values).
- An array is too small for the board. The note says so.
- The file has data that the engine does not know, for example a layer of an unknown type in the stackup, a tolerance in a height or more than one part in a value.

If a value has an error, the limit is compared with both ends of its range. With more objects, the range contains the worst value of each of them, and not only that of the object that looks worst.

### Error of a distance

This is the error of a straight distance between two objects of the board:

| Nearest places | Error |
| --- | --- |
| The shortest line between them is along an axis of the board, and the half of each size is a whole number of nanometres. Pads have an angle of 0, 90, 180 or 270 degrees. | 0. A distance that is equal to the limit passes. |
| Another angle or size, without a curve | 2 nm |
| One of the two objects has a curve | 1 µm |
| Both objects have a curve | 2 µm |

An arc of a track or of the board edge, a drawing with a circle, an arc or round corners, a custom pad and a pad with cut corners have a curve. A straight track, a round or oval pad, a rectangular pad with round corners, a via and filled copper have none, because the engine knows their exact radius. Another pair that is almost as near can have a larger error. Then the range also contains the smallest possible distance of this pair.

If a counterbore can remove the copper at one end of the smallest distance, the real distance is larger. Then the check is incomplete.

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
- New copper and moved parts keep 0.2 mm to other copper and holes, and 0.5 mm to the board edge. They do not go into a rule area that does not permit them. A hole in a rule area counts as a part of the area. The rules of the project can need more space, so run the design rules check of KiCad after the edits.
- This is also true between the edits of one correction. Before the engine gives a correction, it compares all its new copper with the board after the edits and with the other edits. This check is the same for all rules. If it fails, there is no correction.
- A part does not go over the hole of a pad, also not over a pin of a part on the other side. A part with a zone of its own or with a text on copper does not move, because the new place of this copper is not known.
- The outline of a text on copper is not known. New copper and moved parts keep away from a square that contains the letters at each angle. Also the place of a table, a dimension or an image on copper is not known. Then nothing new goes to its layer.
- A locked part, via or track does not change.
- A move does not move the traces of a part. Route them again.
- A correction meets the limit, also with the error of the new value. If this is not possible, five rules give a correction that is a part of the way:
  - loop inductance: the upper bound gets at least 10 % smaller, but not always the value;
  - missing ground via: fewer layer changes are without one;
  - order of the values: fewer capacitors are in the wrong order;
  - overlapping courtyards: one part moves, and the other pairs stay;
  - height: the highest part moves out of the area, and the next one stays.
- If the engine finds no such correction, the result has none.

## After an edit

`cp_measure_board` compares the objects of the new board with those of the last one. Each measurement has a list of what it read: nets, parts, areas of the board and settings. If nothing of this list changed, its answer stays valid. The caller does not need to say what an edit did.

An answer after an edit is equal to the answer of a complete new measurement. The tests compare both after each edit, and also after many edits: the state, the value, the error, the counts, the places, the note and the correction. There is one exception. If two objects are equally near and an edit only changes their order in the file, the old answer can name the other object.

The order of the objects in the board file, and the order of the objects with the same role in the obligation, change no state, value, error or count. Some calculations add numbers in the order of the file, or choose between two equally short ways, so their last digits can be different. The difference is always within the error of the two values:

- an impedance and a voltage: some nanounits;
- `general.trace_length` with arcs: below 1 µm, and its error below 0.3 µm. If short tracks of the net overlap, for example at a via, the order decides which of them count, as in KiCad. The largest difference in the tests was 0.25 mm of 57 mm;
- `switching.node_area`: some millionths of a square millimetre, and `heat.copper_area`: below 0.001 mm²;
- `protection.connector_distance` and `protection.side_branch` along an arc: below 0.02 µm, and the error below 0.06 mm;
- `decoupling.loop_inductance`: some millionths of a nanohenry. If two ways through different vias are equally short, the way that counts has another limit for its inductance: in one test, the range was 1.21 nH to 7.02 nH or 1.21 nH to 7.67 nH. Both ranges are correct;
- `isolation.bridges`: the number of examined objects.

A value that is equal to its limit can then be `not_checked` in one order and a `pass` or a `fail` in the other one. It is never a `pass` in one order and a `fail` in the other one. If two places are equally bad, the answer can name the one or the other.

## Speed

Measured on the test board with 500 parts and two planes, on a cloud computer. The first row has 50 obligations of most rules, 1,861 together. The second row also has the loop inductance of 150 decoupling capacitors.

| Obligations | Full check, limit 1 s | After a move of one part, 95 % of the moves, limit 50 ms |
| --- | --- | --- |
| 47 rules | 0.35 s | 20 ms |
| The same and 150 loops | 1.05 s | 42 to 53 ms |

A second computer (Intel Core i9-10850K, Linux in WSL, with other programs on it) needed 0.36 s to 0.62 s for the first row, and 14 ms to 24 ms after a move. A later form of the geometry needs about two thirds of this time: on the same computer with MSVC, the first row went from 0.43 s to 0.29 s, and a move from 16 ms to 13 ms. The search for unknown copper and the comparison of all parts of a feedback net do not change this. The speed test has no limit in a build with a sanitizer, because the time says nothing there. It still compares the results with those of a new measurement.

The times after a move are with the same statement about the fills before and after it. The first edit after a fill removes the statement. Then each rule that depends on fills is measured again one time, which needs the time of a full check. The same is true after KiCad filled the zones again.

The loop inductance reads only the copper near its pads, so a move makes only the loops near the changed copper old. A new fill of a zone counts as a change only at the places where the copper is different.

The rules below need more time for each answer. Most of them need the complete ground or supply net, so a move of a part with a pad on this net makes nearly all of their answers old. A board with many of these obligations does not meet the limits.

| Rule | Time for each answer | Why |
| --- | --- | --- |
| `heat.copper_area` | 24 ms | A new mesh of the filled copper for each pad |
| `switching.feedback_distance` | 17 ms | The distance to each edge of the plane |
| `oscillator.plane_edge_distance` | 9 ms | The distance to each edge of the plane |
| `protection.trace_width` | 8 ms | The width of the copper at each of up to 256 vias of the ground plane. The rules keep these widths until the copper changes. |
| `protection.side_branch` | 7 ms | A way from each of up to 256 positions |
| `return.unconnected_copper` | 6 to 8 ms, one for each board | It reads the complete board |
| `decoupling.loop_inductance` | 5 ms | The shortest ways through the ground and the supply, and the magnetic field of the loop |
| `oscillator.signal_distance` | 4 ms | All copper of other nets near the oscillator |

The other rules of this kind need at most 2 ms for each answer: `critical.guard_ring_gaps`, `switching.loop_length`, `switching.loop_layers`, `return.ground_via_distance`, `return.missing_ground_via`, `return.ground_splits`, `pair.spacing`, the rules of `isolation`, and the other rules of `oscillator` that use the ground plane. But the first answer after each move joins the copper of the ground net again, which needs about 50 ms on this board. The first impedance of a cross-section needs 45 ms for one trace and 0.35 s for a pair, and the others use this result. `current.voltage_drop` needs 0.15 to 0.25 s for each net.

A larger board needs more time. The first measurement joins the copper of the ground net, and this takes some seconds on a board with ten layers and more than 1,000 parts. On a board of 71 MB with 1,508 parts and a ground plane on six layers, each mesh of the ground on one layer has 250,000 triangles. There, 160 obligations of `impedance.single`, `return.plane_crossings`, `return.ground_via_distance` and `return.missing_ground_via` needed 96 s on the second computer. The meshes of the filled zones, which decide what is in a clearance hole, have their own memory. Without it, they removed the meshes of the copper from the common memory, and the same obligations needed 211 s.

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

The paired runs compare both programs: `ctest -R installed_measure_kicad`. They measure random boards and the boards in `fixtures/`, and give KiCad limits just above and just below each value. A difference without a known cause is a failure.

### Known differences

The definition of a rule, or a limit of KiCad 10.0.9, permits these differences. The name is the one in the results of the paired runs. The runs check the cause of each difference that has a name. For the names `zones`, `two-layers`, `arc`, `over-edge` and `track`, a separate calculation must also give the value of Copperline. The differences of `pair.gap` and `pair.uncoupled_length` are in the [page of the pairs](measurements/pairs.md).

| Rule | Name | Difference | Stricter |
| --- | --- | --- | --- |
| `critical.spacing`, `isolation.clearance` | | KiCad accepts a distance that is up to 0.5 µm smaller than the limit. This does not apply to two zones. | Copperline |
| `critical.spacing` | `fan-out` | Copperline does not count the pads of a part that has both nets, and the traces from them. KiCad does. | KiCad |
| `critical.spacing`, `isolation.clearance` | `zones` | KiCad compares two zones only if the boxes around their copper touch. It finds nothing for two zones beside each other. | Copperline |
| `isolation.clearance` | `two-layers` | KiCad compares only copper on the same layer. | Copperline |
| `critical.spacing`, `isolation.clearance` | `arc` | From an arc to a via, a round pad or another arc, the distance of KiCad is sometimes not the smallest one. It can lose the end of the arc through a rounding error, or keep a larger distance of two arcs. | Copperline |
| `critical.spacing`, `isolation.clearance` | | KiCad ignores the width of the line of a circle on copper. Example: a circle with a line of 0.4 mm is 0.7 mm from a track, and KiCad gives 0.9 mm. | Copperline |
| `critical.spacing`, `isolation.clearance` | | For a pad with cut and round corners, the distance of KiCad is 1 to 4 µm larger. | Copperline |
| `current.copper_width` | | KiCad accepts a connection that is up to 12 µm narrower than the limit. | Copperline |
| `current.copper_width` | `track` | KiCad finds a narrow place only between two corners of the copper, and not in a track. | Copperline |
| `current.copper_width` | `branch` | KiCad measures all copper of the net. Copperline measures the widest path, and the note gives the width of the other ones. | KiCad |
| `current.copper_width` | `touch` | KiCad also measures where two objects only just touch, or almost, and wider copper connects them too. For KiCad, two round objects are connected if they are less than 10 µm from each other. For example, two tracks of 0.8 mm end in two vias beside each other. Their round ends touch in a neck of 0.61 mm, and KiCad gives this value. But the current also goes through the first via, a track of 0.8 mm on the other side and the second via. The narrowest place of this way is 0.8 mm, and Copperline gives this value. | KiCad |
| `current.copper_width` | `small-pad` | KiCad finds a narrow place only between two pieces of copper that are both larger than the limit. It finds nothing at a pad that is smaller than the limit. | Copperline |
| `current.copper_width` | `round-edge` | The lines of KiCad for a round edge are outside of the copper by up to 5 µm. Where two round edges meet, the copper is then much wider. | Copperline |
| `current.copper_width` | `other-net` | For a narrow track beside a via of another net, KiCad sometimes names this via. The violation then has the name of a net that has no copper there. The result changes from one run to the next. | KiCad |
| `isolation.creepage` | `over-edge` | KiCad never goes over the edge of the board. | Copperline |
| `isolation.creepage` | | KiCad also measures on the inner layers. | KiCad |
| `isolation.creepage` | | KiCad does not use the smallest groove width, and goes around each slot. | Copperline |
| `isolation.creepage` | | KiCad can give a value that is too small around two holes that overlap or are less than 2 mm apart. | KiCad |
| `isolation.creepage` | | KiCad can give a value that is too small if an arc of copper is near a round hole: it takes the arc as a full circle. | KiCad |
| `mechanics.courtyard_overlaps` | | KiCad does not count a part without a courtyard. Copperline is then incomplete. | Copperline |
| `general.via_count`, `matching.via_difference` | | KiCad counts no vias if the project does not use the stackup height for lengths. Each maximum then passes. | Copperline |
