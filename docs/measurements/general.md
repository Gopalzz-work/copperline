# General rules

These rules measure one net or two objects. They have no fix, because no single edit is good for each kind of object. The rule for a check by a person never has a result.

| Rule | How it measures | Error | Incomplete |
|---|---|---|---|
| Trace length (`general.trace_length`) | The smallest and the largest routed length of the nets that are the subject. The length is the one of KiCad: see "The routed length" for nets with the same length. | Some nm for a simple net. See the limits of the routed length. | A net is not completely routed, or the setting for the height of the vias is not known and changes the value |
| Number of vias (`general.via_count`) | The smallest and the largest number of vias of these nets. As in KiCad, a pin with a plated hole is no via, also if the net changes its layer there. | 0 | A net is not completely routed |
| Distance (`general.distance`) | The smallest and the largest distance from copper to copper between the subject and each other object, in the plane of the board. The shapes and zones on copper of a footprint, such as an antenna, are copper of the part. They are also copper of each pin and net whose pads they touch. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance) | An object has no copper, or a zone has no fill. A text on copper of a part can be nearer than the result. |

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Trace length, number of vias | The net is completely routed. For the length, the project says if the height of the vias counts, or this does not change the value. |
| Distance | Both objects have only copper with a known shape: no zone without a fill, no text on copper and no counterbore. |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a zone of such a net without a fill, a hatched drawing or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this. For the number of vias, only a counterbore has an effect, because it can divide the net. Other copper is no via.

**Known limits**

- A part or a pin as the subject of the first two rules gives all its nets.
- Distance: each object that is not the subject counts, also a part with the role of a reference. A net with this role does not count, because it only says which net is the ground.
- Distance: between two nets, the fan-out of a part that both nets connect to does not count. If drawn copper of this part is nearer to the other net than the result, the check is incomplete.
- Distance: the index has no place for a text box or a table on copper. A part with one is not compared.
- Distance: a pin or a net with more than 512 pieces of drawn copper, or a part with more, is not compared.
- Distance: for two very large nets the check needs some seconds, because it compares all their objects: 12.6 s for the ground net and the 3.3 V net of a board with 1,500 parts. All other checks need less than 1 ms there.
