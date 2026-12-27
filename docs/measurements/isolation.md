# Isolation

The subjects are the parts across the barrier, such as an optocoupler, a transformer or a safety capacitor. Two nets with the role "reference" name the two sides, usually the two ground nets.

**The side of a net.** The check starts at the two references and goes from net to net through all parts that are no subject. Each net that it comes to has the side of its reference. A net that only the pins of the subjects have gets the side of the nearest pad with a side. A pin with a number and without a net has the side of its part, or of the nearest pad. All other copper has no side.

The three checks give no value if a part that is no subject connects the two sides. The note names this part. It is an error of the board or of the obligation. The checks are incomplete if a net of a subject has no side, for example the middle tap of a transformer.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Clearance (`isolation.clearance`) | The smallest straight distance between the copper of the two sides, seen from above, on the same layer or on two different ones. A plated hole has copper at its wall on each layer, also where the pad or the via has no ring. It is 0 if they overlap. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance). All copper that can be the nearest counts, so a curve that is not more than 2 µm farther away also gives its error. | Incomplete if a zone without a fill or a text on copper can be nearer than the result | Moves the part with the nearest pad away from the other side. Only if it is no subject and all other copper of its side is good. No fix if a hole of the part without a ring is then too near. |
| Creepage (`isolation.creepage`) | The shortest way along the surface of the board: on the top face, on the bottom face, and over the edge of the board or the wall of a hole from one face to the other one. It goes around each slot, cutout and hole without a plating. As in KiCad, a via has its largest ring on each face that it comes to, and a pad without a ring has its hole. | 2 nm for a straight way between straight edges, 1 µm from a round pad or a via, some µm around curves, up to 60 µm over the edge | See below | None. A person must decide about a slot or another placement. |
| Copper without a side (`isolation.bridges`) | Counts the pieces of copper without a side between the two sides, on all layers. Such a piece is nearer to each side than the other side is there. All copper that touches is one piece, also through vias, plated holes and the copper of a net tie, at each distance from the subjects. Different parts of one piece can be nearer to the two sides. | 0 | Incomplete if a side has no copper, if a text on copper is possibly between the sides, if a zone without a fill can change which copper is between the sides, and if there is too much copper to count: the check then has no value and no `fail` | None |

**Slots and the groove width.** The project has a smallest groove width ("Minimum groove width" in KiCad). Dirt can fill a slot that is narrower, so the way goes straight across it. The note gives this width and the width of the narrowest slot.

- If the width is 0 in the project and the way goes around a slot, the check is incomplete. The value is then the longest possible one: a FAIL is sure, and a PASS is not.
- A slot in the edge with more than one width, such as a wedge, can be narrow at one end only. The way then crosses it only where it is narrow. The value is the longest possible one, and the error goes down to the length straight across the slot. So the check is often not decided. Give the slot parallel walls.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Clearance | Each net of the subjects has a side, and no other part connects the two sides. All copper of the two sides near the result has a known shape. A text, a hatched drawing, a zone without a fill or a counterbore only counts if it can change the result: if it is nearer to the other side than the result, or if it can cut the copper of the result. |
| Creepage | The same. The lines of the edge and of the cutouts are closed and do not cross, no copper goes over them, and the project gives the groove width if the way goes around a slot. |
| Copper without a side | The same as for the clearance. All pieces of copper between the sides fit into the memory of the check, and no text is between the sides. A zone of a side without a fill makes the space between the sides narrower. So the value is only proven if no copper without a side can be between them with the fill or without it. |

**Known limits**

- KiCad has its own check for the creepage. It compares each layer alone, and never goes over the edge. Without a hidden setting ("EnableCreepageSlot") KiCad 10 does not use the groove width: it goes around each slot. The engine gives the same value as KiCad for boards with a groove width of 0, with copper on one face only, without tracks that are arcs, and with holes that are 2 mm or more apart. Around two holes that overlap or are nearer, KiCad can give a value that is too small: 9.91 mm and 11.74 mm in two tests. The engine gave 10.33 mm and 12.55 mm, and a separate calculation the same. At an arc, KiCad can give a value that is much too small: in one test it gave 21.4 mm, and the correct value was 31.2 mm.
- Only the two outer faces have a creepage distance. Copper on inner layers has a clearance, and the insulation between the layers is not a part of these checks.
- The solder mask does not make the creepage distance longer or shorter.
- Copper without a side: a part that connects two pieces, such as a resistor of 0 ohm, does not make them one piece. Only copper does.
- Copper without a side does not make the creepage distance shorter. Use the rule "copper without a side" together with the creepage.
- If copper of a side goes over the edge or over a hole, the creepage check is incomplete.
- If a cutout separates the two sides completely, there is no way along the surface. The creepage check is then incomplete and has no value.
- If lines of the board edge cross or touch each other, for example at a slot that goes over the edge, it is not known where the board is. The creepage check is then incomplete and has no value. Draw the slot as a part of the edge.
- If the thickness of the board is 0 in the file, and the two sides have copper on different faces, the ways over the edge are not compared. The creepage check is then incomplete: a FAIL is sure, and a PASS is not.
- A plated edge of the board is not known to the check, because the board file has no copper there.
- The checks measure only the board. They do not include the parts themselves, the degree of pollution, the voltage and the altitude. The limit must include them.
- The fix for the clearance moves only the part. Its traces stay where they are, so route them again.
