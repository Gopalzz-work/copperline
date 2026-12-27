# Path of the return current

The subject is a net, or a pin or a piece of copper on it. "The trace" is all tracks of this net. A part as a subject is not compared, because it has more nets: the note asks for the name of the net. The checks of a trace are incomplete if the net is not completely routed, and if the board has no edge or a zone without a fill that can be a plane.

**Reference plane.** It is the nearest plane layer, counted through the board with the stackup. If one plane layer above and one below are equally near (1 µm), both count. If the board file has no stackup, the nearest layer of an inner trace with planes on both sides is not known, and the check is incomplete.

The reference is always copper of another net. A plane of the net of the trace itself does not count as its reference.

**Pairs.** Two subject nets are a pair. With more nets, the rank gives the lines of a pair, or without ranks the names: one name has a "+" or "P" where the other one has a "-" or "N", and only digits follow. The common clearance hole of two vias or adjacent pins of one pair is no slot for this pair, if it is not larger than the limit below.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Plane crossings (`return.plane_crossings`) | Follows the middle line of each track above the reference plane of each net there. It counts the places without copper beneath them. Parts that touch, or that end at the same via or pad, are one place. The worst place is the longest one, and its point is where the trace leaves the plane. | 0 | Absent if no other layer is a plane layer. A zone or shape on the net of the trace has no middle line, so it counts as not compared. | None. A crossing needs a new route or another plane. |
| Layer change without a ground via (`return.missing_ground_via`) | Finds each via and plated pad that has other copper of the net on two or more layers. If the area that is the reference is not the same before and after, a ground via or plated ground hole must be on both areas. The value is the number of layer changes without one. | 0 | The same as above. Incomplete if the tracks at one end of a layer change have different references | Adds one or two ground vias at the nearest free places |
| Distance to the ground via (`return.ground_via_distance`) | The same search. The value is the longest distance from such a layer change to the nearest ground via that connects its areas, from copper to copper. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance) | Absent if a layer change has no such via on the board. None found if the reference never changes. | Adds one or two ground vias. Only if the value is then inside the limit. |
| Copper without a connection (`return.unconnected_copper`) | Connects all copper of each net that touches, and counts the tracks, vias, zone areas and copper shapes that connect to no pad. | 0 | Incomplete if a zone has no fill. Copper of its net that connects to no pad is then not compared, because the fill can connect it. | None. The places name each object, so that a person can delete or connect it. |
| Ground splits (`return.ground_splits`) | Counts the areas of the ground planes on each plane layer. Areas that vias connect to the same area of a ground plane on another layer count as one. The value is the largest count of a layer, minus 1. | 0 | Absent without a ground plane. Incomplete if a ground zone has no fill. | None |

**The fix for a ground via.** The engine looks on 40 circles around the layer change, each 0.1 mm larger, at 24 angles. A place is free if the new via has 0.2 mm to all other copper and holes and 0.5 mm to the board edge, and if it is completely on both areas. Two new vias of one correction also keep 0.2 mm from each other. The new via is as large as a through via of the trace, or 0.6 mm with a hole of 0.3 mm. The prediction uses the same functions as the measurement. Fill the zones again after the edit.

**Clearance holes.** The hole around one via or one pad is no opening of the plane if no two points of it are more than 4 mm from each other. The kind and the angle of the pad have no effect. Each larger hole counts as an opening, and the pad in it is not above the plane. The opening around a pad of the net of the plane itself, such as a thermal relief, is no opening. The largest usual hole gives the limit: the round pin of a terminal block with a pitch of 5.08 mm has a pad of 3 mm with a clearance of 0.5 mm. A square pin of this size has a larger hole, and thus an opening. The definition of the rule has no limit for the size, so the check is stricter than the definition. See "Clearance hole" in [layout measurements](../layout-measurements.md#words) for the shape of such a hole.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Plane crossings | The net is completely routed. Each track and arc has a known reference plane. The engine compares the outline of the plane with the complete middle line, and not only at samples. A zone or a drawn shape of the net is not compared, so there is no `pass` with one. |
| Layer change, distance to the ground via | On each side of each layer change, all tracks that go away from it come to one and the same plane area, not farther than 4 mm along tracks, pads and vias. The net does not go on in a zone or a drawn shape before this area. |
| Copper without a connection | Each zone of the net has a fill. A text on copper is not compared, because the definition does not count it. |
| Ground splits | The board has an edge, and each zone of the ground net has a fill. |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a zone of such a net without a fill, a hatched drawing or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this. The ground net has an effect only in the rules that search for ground vias and ground areas. A ground zone without a fill also changes them if it can be the largest area of a plane layer. A zone of another net without a fill has an effect on `return.plane_crossings`, `return.missing_ground_via` and `return.ground_via_distance` near the trace: it can be the reference plane at this place, or an opening in it. An exception is `return.plane_crossings`: there it counts up to ten times the thickness of the board from the rectangle around all copper of the net of the trace. This is the same if the obligation names a pin, a via or a track of the trace.

**Known limits**

- Plane crossings: only the middle line of a track counts, not its edges. A gap shorter than 0.025 mm along the line does not count, because the outline of a round hole has an error of this size there.
- Plane crossings: a part of the trace without a plane from its start to its end gives one place at its start.
- Ground via: at a layer change, the reference is the area at the via. If the via is not above the plane there, it is the area at the first point of the trace that is above it, not farther than 4 mm along the copper. The engine follows the trace over each joint of two tracks, through each pad and into each branch, so it makes no difference if a trace is one track or many. If two branches come to different areas, if the trace has no plane for more than 4 mm, or if the net goes on in a zone or a drawn shape before the first area, the reference is not known. This layer change does not count, and the check is incomplete. It is a `fail` only if other layer changes prove it.
- Ground splits, ground via: a plane needs filled copper of a zone. The ring of a via or a trace of the ground net on this layer is no plane.
- Ground via: a via that connects only islands, and not the main area of a ground plane, is no ground via.
- Ground via: if the trace ends on a layer without a plane on its way, and this way is not longer than 4 mm, the layer change does not count here. The note gives the number and refers to the plane crossings.
- Ground via: if the trace changes to a plane of another net, such as from ground to a supply, no via can connect the two planes. The change counts as missing, and the note says so. A capacitor between the two planes does not count.
- Copper without a connection: letters and other text on copper do not count. Copper without a net connects to all copper that it touches, so a drawn antenna that touches a pad has a connection.
- Copper without a connection reads the complete board, so each edit starts this check again.
- On a board with more than 20000 tracks, the first check needs some seconds, because it reads the copper of the planes. After that, a check needs between 2 ms and 400 ms.
