# Heat

The thermal pad is the pad of the subject pin, or the largest pad of the part. Other pads of the same pin belong to it if they have at least 1/4 of its area. An area is copper that is connected at least as wide as the smaller side of the thermal pad. Traces do not count.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Thermal vias (`heat.pad_vias`) | Vias and plated holes with their center in the thermal pad that connect to the area of the next rule. The note gives the vias that reach only other copper, and names the vias beside the pad. | 0. If two areas can both be the largest one, a half of the difference between their numbers of vias | Two or more different largest pads: name the pin. No value if the pad reaches more than 64 areas |
| Contact with a plane (`heat.plane_contact`) | The largest area of filled copper on another layer that such a via reaches. Its ring on the area is sufficient. If the pin has an equal pad on each side of the board, the thermal pad is the one on the side of the part. If two areas can both be the largest one with their errors, for example two equal pours, the number of thermal vias is a range over both of them. The note gives the vias that connect only through spokes, and the copper behind a neck. | Below 1 mm² with straight edges. More with many curves, or if the neck is not at one clear place | The same |
| Copper area (`heat.copper_area`) | The pad and the filled copper that connects to it on its layer. A plated pin uses the layer with the largest area. If a pin has an equal pad on the other side of the board and plated holes between the two, the side with the largest area counts. Of several largest pads, the one with the smallest area counts. | The same | Two or more different largest pads: name the pin |
| Distance to sensitive parts (`heat.sensitive_distance`) | The smallest distance between the courtyards of the hot part and of each listed part. Without a courtyard, the shapes of the part count. | 2 µm | A part without a courtyard and without shapes |
| Temperature (`heat.temperature`) | The ambient temperature, as a lower limit | 0, but the value is only a lower limit | Always incomplete |

**Clearance holes and spokes.** The hole around one via or pin of another net makes no neck, and also not the thermal relief of a pin or via. The check fills these holes, looks for necks, and then subtracts the area of the holes again. Of a hole that is only partly in the area, it subtracts only this part. A pad of the net that is in such a hole and does not connect to the zone is no copper of the area. A trace does not count as copper here. If a trace is near a pad with a relief, the check looks for the holes in the copper without traces, because a trace from the pad to a via divides the relief.

**Relief of the thermal pad.** A spoke of the thermal pad is no neck. The relief of this pad can join another opening, for example the hole around the next pin, or the outside of the zone. So the check fills the gap around each pad of the pin, and around each plated hole of the part in the thermal pad. The width of the gap comes from the board file, with 0.02 mm more, because KiCad makes round reliefs with straight sides. Nothing else of the opening is filled.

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
- The drill holes are not subtracted, and the vias in an area count as copper.
- The gap of a relief comes from the pad or the zone. A rule in the `.kicad_dru` file can give another gap, and the engine does not read this file. A larger gap that joins another opening is then possibly a neck, so the area is too small.
- The relief of another pin or via can join an opening that goes farther than 1.5 mm from this pin. This is then no relief, and the copper beside it can be a neck.
- The smaller side of a pad with a special shape is that of its box, but not more than the largest circle in it.
- The thermal pad itself is measured without its solder mask or paste.
