# Switching converters

No rule of this group has a fix, because a better loop, node or feedback trace needs a new route.

**The loop.** The subjects are pads in the order of the current, for example input capacitor, switch, low switch, ground, and back to the capacitor. Two pads that follow each other are on one net or in one part. The loop is one closed line through the middle of each pad: the shortest way along the copper between two parts, and a straight line between two pads of one part. If a pin has more pads, the pads with the smallest sum of distances count. If the loop has a capacitor with others in parallel, the one with the shortest loop counts.

| Rule | How it measures | Error | Incomplete, absent or none found |
|---|---|---|---|
| Length of the loop (`switching.loop_length`) | The length of this line, with the height of the vias. The note names the pads and the longest way. | About 1 µm for each way, and up to 7 µm for an arc | Incomplete if the copper does not connect the pads, if a capacitor of the loop that the obligation names is marked as not fitted, if a subject is not a pad, or if two pads that follow each other have neither the same net nor the same part. Also above 16 pins or 128 pads. |
| Layers of the loop (`switching.loop_layers`) | Counts the copper layers on this line. The places are the first via of each way. | 0 | The same |
| Area of the switch node (`switching.node_area`) | The copper area of the net on all layers: pads, tracks, vias and zones. Overlapping copper counts one time. | Usually below 0.02 mm². It grows with the length of the round edges. | Incomplete if the net is not completely routed or if a zone has no fill. The value is then a smaller limit, so it can fail but not pass. A counterbore near the copper of the net removes the value, because the area can be smaller. Not examined without a net, or with more than eight nets. |
| Distance of the feedback net (`switching.feedback_distance`) | The smallest distance from the feedback net to the switch node and to the area of the inductor. Copper with a ground plane between does not count. The fan-out of a part with both nets does not count. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance). At most 0.5 % of the distance, or 0.01 mm, if a plane is on a layer between. | None found if a plane hides all copper. Not applicable if the feedback net is a net of the inductor, because the converter then senses at its output. Incomplete if a net is not routed, or if the inductor has neither a courtyard nor shapes. Also if the plane has too many openings near the two nets: the note says this. |

**When a plane is between.** The straight line from one place to the other must stay above the copper of the ground plane, and the copper must go at least 0.1 mm past this line on each side. The hole around one via or one pad is no edge if no two points of it are more than 4 mm apart: see "Clearance hole" in [layout measurements](../layout-measurements.md#words). The engine compares each piece of the feedback net with each piece of the other copper, and not only the nearest pair. If the copper of the plane is proved to be between all places of two pieces, it hides them. If not, the engine divides the longer piece, until the piece has no effect on the result: about 0.5 % of the distance, or 5 µm. If it is still not certain then, because the edge of an opening is less than 0.1 mm plus about 2 % of the distance beside the line, the value is a range: from this distance to the nearest one that is certain. So such a place can make the check `not_checked`, but it gives no `fail`. So it does not miss a narrow opening, also not behind a nearer place that the plane hides. It looks at 500,000 pairs at most. If this is not sufficient, the check has no value.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Length and layers of the loop | Two pads that follow each other are on one net with a way through known copper, or in one fitted part. Each zone of these nets near the loop has a fill. Near is up to 20 mm, or the complete board if the loop is longer. |
| Area of the switch node | The net is completely routed, and each of its zones has a fill. |
| Distance of the feedback net | The feedback net and the switch node are completely routed. Each zone near the two nets has a fill: a ground zone without a fill can hide the switch node, and a zone of another net can be an opening in the ground plane. Near is up to 10 mm, or the complete board if the value is larger. The search compared all pairs of pieces up to the result, with all openings of each ground plane between them. |

**Known limits**

- The length goes through the middle of each pad. A large thermal pad makes the loop longer than the real one.
- The shortest line is not the middle of the current in wide copper. It shows the size of the loop and not its inductance.
- The area of the switch node includes the area of the via holes, and the pads and rings on each layer.
- If the obligation does not name the ground net, each plane can hide the switch node. The result is then a range from the distance without planes to the distance with them, and the note asks for the name of the ground net.
- If two planes have openings at different places, the result is also a range.
- The fan-out of the inductor is that of the parts with its switch net.
