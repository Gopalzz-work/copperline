# Nets with the same length

The members of a group are the nets of the obligation, and the nets of its part and pin objects. A net with the role of a reference is no member. Each member must be completely routed. If not, the check is incomplete and the note names the net. With only one net that the check can compare, it is incomplete without a value. No rule of this group has a fix, because a longer trace needs a new shape around all other copper. The note says which net is shorter and by how much, and gives all lengths of a group of 3 to 8 nets.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Spread of a group (`matching.group_spread`) | The largest minus the smallest routed length. | 2 times the largest error of a length | A length is not known, or the setting for the height of the vias is not known and changes the value |
| Skew of a pair (`matching.pair_skew`) | The difference between the lengths of the two lines. With parts in series, the lengths of all nets with rank 1 and of all nets with rank 2 are added. | The errors of all lengths | The same, or if the objects are not the nets of two lines |
| Difference of vias (`matching.via_difference`) | The largest minus the smallest number of vias. As in KiCad, a pin with a plated hole is no via, also if the net changes its layer there. | 0 | A net is not completely routed |
| Layers (`matching.layers`) | The copper layers with a track, a zone or a shape of the nets. Vias and pads alone do not count. | 0 | The same. The value is that of the complete nets, so more layers are possible. |

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Spread, skew | At least two nets are completely routed. Each length is one that KiCad calculates correctly, and the project says if the height of the vias counts, or this does not change the value. |
| Difference of vias, layers | All nets are completely routed. For the layers, each zone of them has a fill. |

### The routed length

The length is the one that KiCad 10.0.9 compares with its rule `length`: the middle lines of all tracks and arcs of the net, plus the height of each via between the layers that it connects, plus the length to the chip that a pad gives. In a via, and in a pad with its middle at the end of the trace, a straight line from the middle to the edge replaces the trace. KiCad counts a net with branches as the sum of all branches, and a track that is there two times counts two times, and does not count zones and shapes. The note says if the net has them.

The project setting "Use stackup height" changes the length of a net with vias. The board file does not have this setting. The program that starts the check must read it from the project file (`board.design_settings.rules.use_height_for_length_calcs`, true if it is not there) and give it in `CpMeasureRevision.heights`. If it is not known, a check is incomplete only if the setting changes its value.

The length was compared with KiCad for 8,520 nets with random shapes, 6,650 pads of all forms with an arc from the middle, 1,560 nets with a corner at the edge of a pad, and all nets of 18 demo boards. The value of KiCad was found to 1 nm with `kicad-cli pcb drc`. Most values are equal or differ by 1 or 2 nm.

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a zone of such a net without a fill, a hatched drawing or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this. For the difference of the vias, only a counterbore has an effect, because it can divide the net. Other copper is no via.

**Known limits**

- KiCad replaces a round edge of a pad by lines up to 5 µm inside of the edge. If a trace crosses this edge at an angle, the length can differ by up to 2 µm for one pad. This is a part of the error. An arc has a larger error at such an edge: 1.5 µm for one pad at 90° between the arc and the edge, 5 µm at 45°, and more at a smaller angle. The largest difference in the tests was 4.1 µm. For a custom pad, and for a pad with round and cut corners, the check uses this error at each edge.
- If a trace has its end directly on the edge of another pad of the net, KiCad can cut the trace at one side of the pad or at the other one. This can change the length by some millimetres. The error then has this difference.
- KiCad takes the objects in the order of their addresses in its memory. Where this has an effect, the error has the difference. All orders of three vias are tried. If more than three vias cut one trace, the error can miss a part.
- For some arcs that end in a via or a pad, KiCad itself has a wrong length. The check is then incomplete, and the note says so.
- The checks assume that the project has the default of 5 µm for the largest error of a curve.
