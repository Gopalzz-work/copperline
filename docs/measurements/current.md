# Traces and vias with a large current

With two or more pins on a net, the path is between these pins. With a net only, it is each path from pad to pad. A path through a part, such as a fuse, has its pins on two nets: each net counts. All rules are incomplete if the net is not completely routed or if a zone of it has no fill. The note then names two pads without a connection.

| Rule | How it measures | Error | Incomplete or none found |
|---|---|---|---|
| Copper width (`current.copper_width`) | The narrowest copper of the widest path, in tracks, pours, pads and in the contact at the edge of a pad. A straight or curved track gives its width from the file. The note gives the narrowest copper of the other branches, and says that the plating of vias is not included. | 0 in one track. In a pour 0.1 µm. More where curved edges cross: usually some µm, and much more if they cross at a small angle | Not completely routed |
| Number of vias (`current.via_count`) | The smallest number of vias that divides the two ends of the widest path. Vias through narrow copper beside the change count too. A plated pad of another part counts as a via. | 0 | None found if the path has no layer change |
| Current density (`current.density`) | See below | The range between the two limits | Incomplete if the path goes through holes, because the board file has no plating thickness. Incomplete without the copper thickness in the stackup. |
| Voltage drop (`current.voltage_drop`) | See below | 0, but the value is only a lower limit | Always incomplete |
| Temperature (`current.temperature`) | The ambient temperature, as a lower limit | 0, but the value is only a lower limit | Always incomplete |

**Current density.** Current / (width x thickness), in each branch of the path. Without a second branch, the value is exact. The check does not calculate how the current divides. With branches, it gives two limits, and the value is their middle:

- At least: all of the current goes through the smallest cross-section that the check finds. The check makes at most 16 cuts.
- At most: all of the current goes through the narrowest copper of any branch, with the thinnest copper of these layers.

So the rule passes or fails only if both limits agree. In 48 random grids of tracks, the density from a separate resistor network was always between the two limits.

**Voltage drop.** The highest temperature of the copper needs the cooling of the board, and the drop needs the plating of the vias. Neither the board file nor the obligation gives them. The check guesses neither. It calculates the drop with all copper at the ambient temperature, and with holes that are full of copper. A real board has more. So the rule fails if this drop is above the limit, and else it is not checked. The calculation is that of `calc_copper.h`. All copper is at 40 °C and 0.035 mm thick.

| Layout | Exact drop | Value of the check |
|---|---|---|
| Straight track of 27 mm x 1 mm, 5 A | 71.7 mV | 71.4 mV |
| Straight track of 37 mm x 0.5 mm, 1 A | 39.3 mV | 35.2 mV |
| Pour of 32 mm x 20 mm, 20 A | 17.0 mV | 16.9 mV |
| Tracks of 17.8 mm x 0.8 mm and x 0.4 mm with a fuse between them, 3 A | 106.4 mV | 98.0 mV |

**Temperature.** A calculation needs the cooling of the two sides and the conductivity of the board. The rule fails only if the ambient temperature is above the limit.

**Fixes**

- Copper width and density: wider tracks, if there is a free space of 0.2 mm for them. Density uses steps of 0.01 mm.
- Number of vias: more vias in the copper of the two layers, beside the pads, with a space of 0.2 mm between them. The size is that of a via of the same change.
- Each fix has at most 8 edits. The new value is measured again with the edits, and it must meet the limit. There is no fix for a neck in a pour, for locked tracks, for more than one branch in the density rule, for the voltage drop and for the temperature.
- The filled copper stays as it is in the prediction. KiCad fills the zones again later.

**Known limits**

- A step between two tracks that is smaller than 2.1 µm does not show.
- Copper width: a net with holes does not include the plating in the width. The number of vias is a separate rule.
- Density: the thickness is the nominal one from the stackup. The current crowds at a corner and around a hole: this peak does not count, as the definition says.
- Density: the check looks for its lower limit at the narrowest copper. If all of the current is in another, wider track, the lower limit is too low, but it stays correct. With more than about 16 branches there is no lower limit.
- Voltage drop: with more than two pads, the check uses the two with the narrowest copper between them. The drop in parts, such as a fuse, is not included.
- Voltage drop: the lower limit of a long track is 1 % to 11 % too low. The calculation needs 0.15 s to 0.25 s for a net and about 130 MB, which the program must give.
- On a board with 250 pads and 1200 holes in one net, the width needs 30 ms to 50 ms and the density 60 ms to 130 ms. The speed test ran while other programs used the processors.
