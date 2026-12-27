# Decoupling capacitors

The subjects are the capacitors or their pads. More than one pad of a part is one capacitor. A capacitor that is marked as not fitted is not compared, and the check is then incomplete. It also owns no ground via, so the via beside it can belong to the next capacitor. The maintainer decided this on 2026-12-27. The role "serves" has the supply pin, and the role "reference" has the ground net. With more capacitors, the value is that of the worst one. The other rules of this group are in [loop inductance](loop-inductance.md) and [capacitor values](capacitor-values.md).

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Distance to the pin (`decoupling.pin_distance`) | The straight distance from the copper of the capacitor pad to the copper of the pin on the same net. Of several pads, the nearest ones count. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance) | Incomplete if a capacitor has no pad on the net of the pin | Moves each capacitor that is too far to a free place, the farthest one first. Then it measures all capacitors and all their pins again |
| Own ground via (`decoupling.own_ground_via`) | The shortest way along the copper of one layer from the ground pad to the via of this pad. Each via belongs to one pad only: the engine compares all ground pads and all vias of the net, the shortest way first. A via in a pad belongs to the part of this pad. It is 0 for a pad that is on the ground plane itself. | About 10 µm, or more for a large pad | Absent if a capacitor gets no via. Incomplete without a ground net in the obligation, without an edge of the board, or if a zone of it has no fill. | Adds one via and one track beside each pad that needs it |
| Thin connections (`decoupling.thin_connection`) | For each pad of the capacitor: compares the narrowest copper on the way to the nearest via with the smaller side of the pad. It counts the pads with narrower copper. The spokes of a thermal relief count together. | One for each pad where the two widths are equal in the error of the copper, which is some µm | None found if no pad has a via. A pad without a net is skipped. | Gives the narrow tracks the width of the pad, or adds a via that is nearer. No correction if another pad would then have a thin connection |

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Distance to the pin | Each capacitor is fitted and has a pad on the net of the pin. Only pads count, so other copper has no effect. |
| Own ground via | The obligation names the ground net, the board has an edge, and each ground zone has a fill. The engine compares all ground pads with all vias of the net. A `fail` without a via also needs this: near the capacitor, no counterbore and no text can hide a via or its way. |
| Thin connections | Known copper connects each pad with a via. All widths on this way are tracks, arcs, pads or filled areas. |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a zone of such a net without a fill, a hatched drawing or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this. An exception is the own ground via: there it counts up to 10 mm from the capacitors, or on the complete board if the way is longer. But a ground zone without a fill at any place has an effect if it can be the largest area of a plane layer, or if it can join the largest area to another one, because the rule asks which area is the ground plane.

**Known limits**

- Own ground via: the engine needs the ways of the pads and vias in the neighbourhood too, because another part can have the nearer via. So an edit near them starts this check again. On one ground area with 2,000 pads and 1,000 vias, the first check needs about 0.6 s of processor time.
- The fix for the distance has no result if one of the capacitors has no place that is good for all pins that it serves. It looks at a grid of places with a step of 0.25 mm or more, so it can miss a place if the limit is only a little larger than the smallest possible distance.
- The new via has a diameter of 0.6 mm and a hole of 0.3 mm. Its distance from the pad is a whole number of 0.25 mm. The way along the copper has an error, so this distance must be smaller than the limit by about 0.04 mm, or more for a large pad.
- The track to a new ground via does not go over another via of the net, because the pad would then use this one.
- A part that is locked in KiCad does not move, and a locked track does not get another width.
- A move does not move the traces. Route them again after the edit.
