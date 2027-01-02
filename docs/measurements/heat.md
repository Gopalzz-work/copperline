# Heat

The thermal pad is the pad of the subject pin on the side of the part, or the largest pad of the part on this side. If the part has no pad there, it is the largest one of all. Other pads of the same pin belong to it if they have at least 1/4 of its area, on the two sides of the board. An area is copper that is connected to the pad without a neck.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Thermal vias (`heat.pad_vias`) | Vias and plated holes with their center in the thermal pad that connect to the area of the next rule. The note gives the vias that reach only other copper, and names the vias beside the pad. | 0. If two areas can both be the largest one, a half of the difference between their numbers of vias | Two or more different largest pads: name the pin. No value if the pad reaches more than 64 areas |
| Contact with a plane (`heat.plane_contact`) | The largest area of filled copper on another layer that such a via reaches. Its ring on the area is sufficient. If the pin has a pad on each side of the board, the thermal pad is the one on the side of the part, also if the other one is larger. If two areas can both be the largest one with their errors, for example two equal pours, the number of thermal vias is a range over both of them. The note gives the vias that connect only through spokes, and the copper behind a neck. | Below 1 mm² with straight edges and without a neck. More with many curves. W²/5 more for each neck | The same |
| Copper area (`heat.copper_area`) | The pad and the filled copper that connects to it on its layer. A plated pin uses the layer with the largest area. If a pin has a second pad on the other side of the board with at least 1/4 of the area, and plated holes between the two, the side with the largest area counts. Of several largest pads, the one with the smallest area counts. | The same | Two or more different largest pads: name the pin |
| Distance to sensitive parts (`heat.sensitive_distance`) | The smallest distance between the courtyards of the hot part and of each listed part. Without a courtyard, the shapes of the part count. | 2 µm | A part without a courtyard and without shapes |
| Temperature (`heat.temperature`) | The ambient temperature, as a lower limit | 0, but the value is only a lower limit | Always incomplete |

**Neck.** The heat rules use one geometric definition. W is the smaller side of the thermal pad. It is the same for all layers and for the two sides of the board.

1. *Bare copper* is the filled zones, the filled drawings, the pads and the vias of the net on one layer, without the traces. Only the piece that is connected to the pad counts.
2. *Solid copper* is the bare copper with these openings filled:
   - the complete ring of each thermal relief of the subject pin, with its spokes. This is each place that is not farther from a pad or plated hole of this pin than the gap in the board file plus a half of the smallest width of the zone, because KiCad makes the corners of an opening round with this width. An opening of at most two gaps between two such rings is also filled.
   - the [clearance hole](../layout-measurements.md#words) of each via or pin of another net.
3. A circle with the diameter W starts where it covers the middle of the pad, or for another layer the middle of the via, and moves in the solid copper as far as it can. If the circle does not go from the via into filled copper, a start at the ring of the via is sufficient. Where it cannot go on, the shortest line from edge to edge at this place is the *neck*, and the area ends there. A corner that only gets narrower is no neck.
4. The area is the bare copper before the necks. The filled openings do not count as area.

The copper gets narrower along a way, so the exact place of a neck is not clear. Each neck adds W²/5 to the error, but all of them together add at most the copper behind them.

So a spoke of the thermal pad is no neck, also if its relief joins the hole of the next pin or the outside of the zone. A row of vias with separate holes is no neck. A slot is a neck.

**Two answers.** The definition does not decide two cases: the ring of a relief of *another* pad of the net that joins another opening, and a clearance hole that is larger than 4 mm. `layout_obligation.h` says that openings that overlap are a slot, but the copper is usually wide there. The check calculates the area with these openings filled and with these openings open. The result is the middle of the two, and the error is a half of the difference. If the limit is between the two, the rule is `not_checked`, and the note gives the two areas.

**Corners.** A corner of the copper gets only narrower, so it is no neck and belongs to the area. The thermal pad always counts completely.

**Temperature.** A calculation needs the cooling of the two sides and the conductivity of the board. Neither the board file nor the obligation gives them, and the check guesses neither. So the rule fails only if the ambient temperature is above the limit.

**Fixes** (thermal vias, contact with a plane)

- Move through vias of the net from beside the pad into it, if they are not locked and connect nothing at their old place: no track, no pad, and no zone that needs this via to reach the zones on the other layers. Then add new vias with the size of a via of this net. They are in a grid of 1.2 mm, 1.0 mm or via size + 0.2 mm, with the nearest to the center first.
- Each via must be completely in the pad and in the area, and 0.2 mm from other copper on all layers. A fix has at most 8 edits.
- The new value is measured again with the edits, and it must meet the limit. There is no fix for the copper area, the distance and the temperature.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Thermal vias, contact with a plane | The part has one clear thermal pad, and all areas that its vias reach fit into the memory of the check. |
| Copper area | The part has one clear thermal pad. |
| Distance to sensitive parts | Each part has a closed courtyard, or shapes. Copper has no effect. |
| Temperature | Never for a `pass`. A `fail` is proven if the ambient temperature is above the limit. |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a hatched drawing of such a net or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this.

**Known limits**

- A plane that is narrower than the thermal pad at each via gives 0. If it is filled copper, the error is its area, but at most the square of the width of the pad, so the result is usually not decided.
- If the pour on the back is only some tenths of a millimetre larger than the pad there, the contact with a plane is 0. The area is then only the pad itself, so no usual limit gives another result.
- The reliefs of a pin header beside a tab, or of other pads near each other, can make a wide range. Example: ten pins with a pitch of 2.54 mm and a clearance of 0.5 mm beside a TO-263 give 1,734 mm² with an error of 510 mm². A limit in this range is `not_checked`.
- The drill holes are not subtracted, and the vias in an area count as copper.
- The gap of a relief comes from the pad or the zone. A rule in the `.kicad_dru` file can give another gap, and the engine does not read this file. A larger gap that joins another opening is then possibly a neck, so the area is too small.
- The smaller side of a pad with a special shape is that of its box, but not more than the largest circle in it.
- The thermal pad itself is measured without its solder mask or paste.
