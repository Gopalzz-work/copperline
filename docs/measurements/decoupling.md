# Decoupling capacitors

The subjects are the capacitors or their pads. More than one pad of a part is one capacitor. The role "serves" has the supply pin, and the role "reference" has the ground net. With more capacitors, the value is that of the worst one. The other rules of this group are in [loop inductance](loop-inductance.md) and [capacitor values](capacitor-values.md).

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Distance to the pin (`decoupling.pin_distance`) | The straight distance from the copper of the capacitor pad to the copper of the pin on the same net. Of several pads, the nearest ones count. | 2 nm, or 1 µm at a curve | Incomplete if a capacitor has no pad on the net of the pin | Moves the worst capacitor to the nearest free place, if all others are good |
| Own ground via (`decoupling.own_ground_via`) | The shortest way along the copper of one layer from the ground pad to the via of this pad. Each via belongs to one pad only: the engine compares all ground pads and all vias of the net, the shortest way first. A via in a pad belongs to the part of this pad. It is 0 for a pad that is on the ground plane itself. | Below 10 µm | Absent if a capacitor gets no via. Incomplete without a ground net in the obligation, or if a zone of it has no fill. | Adds one via and one track beside each pad that needs it |
| Thin connections (`decoupling.thin_connection`) | For each pad of the capacitor: compares the narrowest copper on the way to the nearest via with the smaller side of the pad. It counts the pads with narrower copper. The spokes of a thermal relief count together. | One for each pad where the two widths are equal in the error of the copper, which is some µm | None found if no pad has a via. A pad without a net is skipped. | Gives the narrow tracks the width of the pad, or adds a via that is nearer |

**Known limits**

- Own ground via: the engine needs the ways of the pads and vias in the neighbourhood too, because another part can have the nearer via. So an edit near them starts this check again.
- The new via has a diameter of 0.6 mm and a hole of 0.3 mm.
- A part that is locked in KiCad does not move, and a locked track does not get another width.
- A move does not move the traces. Route them again after the edit.
