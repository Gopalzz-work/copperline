# Isolation

The subjects are the parts across the barrier, such as an optocoupler, a transformer or a safety capacitor. Two nets with the role "reference" name the two sides, usually the two ground nets.

**The side of a net.** The check starts at the two references and goes from net to net through all parts that are no subject. Each net that it comes to has the side of its reference. A net that only the pins of the subjects have gets the side of the nearest pad with a side. A pin with a number and without a net has the side of its part, or of the nearest pad. All other copper has no side.

The three checks give no value if a part that is no subject connects the two sides. The note names this part. It is an error of the board or of the obligation. The checks are incomplete if a net of a subject has no side, for example the middle tap of a transformer.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Clearance (`isolation.clearance`) | The smallest straight distance between the copper of the two sides, seen from above, on the same layer or on two different ones. It is 0 if they overlap. | 2 nm, or 1 µm at a curve | Incomplete if one side has a zone without a fill or a text on copper | Moves the part with the nearest pad away from the other side. Only if it is no subject and all other copper of its side is good. |
| Creepage (`isolation.creepage`) | The shortest way along the surface of the board: on the top face, on the bottom face, and over the edge of the board or the wall of a hole from one face to the other one. It goes around each slot, cutout and hole without a plating. | 2 nm for a straight way, some µm around curves, up to 60 µm over the edge | See below | None. A person must decide about a slot or another placement. |
| Copper without a side (`isolation.bridges`) | Counts the pieces of copper without a side between the two sides, on all layers. Such a piece is nearer to each side than the other side is there. All copper that touches is one piece. | 0 | Incomplete if a side has no copper, and if a text on copper is possibly between the sides | None |

**Slots and the groove width.** The project has a smallest groove width ("Minimum groove width" in KiCad). Dirt can fill a slot that is narrower, so the way goes straight across it. The note gives this width and the width of the narrowest slot.

- If the width is 0 in the project and the way goes around a slot, the check is incomplete. The value is then the longest possible one: a FAIL is sure, and a PASS is not.
- A slot in the edge with more than one width, such as a wedge, can be narrow at one end only. The way then crosses it only where it is narrow. The value is the longest possible one, and the error goes down to the length straight across the slot. So the check is often not decided. Give the slot parallel walls.

**Known limits**

- KiCad has its own check for the creepage. It compares each layer alone, and never goes over the edge. Without a hidden setting ("EnableCreepageSlot") KiCad 10 does not use the groove width: it goes around each slot. The engine gives the same value as KiCad for boards with a groove width of 0 and with copper on one face only.
- Only the two outer faces have a creepage distance. Copper on inner layers has a clearance, and the insulation between the layers is not a part of these checks.
- The solder mask does not make the creepage distance longer or shorter.
- Copper without a side does not make the creepage distance shorter. Use the rule "copper without a side" together with the creepage.
- If copper of a side goes over the edge or over a hole, the creepage check is incomplete.
- If a cutout separates the two sides completely, there is no way along the surface. The creepage check is then incomplete and has no value.
- A plated edge of the board is not known to the check, because the board file has no copper there.
- The checks measure only the board. They do not include the parts themselves, the degree of pollution, the voltage and the altitude. The limit must include them.
