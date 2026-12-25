# Switching converters

No rule of this group has a fix, because a better loop, node or feedback trace needs a new route.

**The loop.** The subjects are pads in the order of the current, for example input capacitor, switch, low switch, ground, and back to the capacitor. Two pads that follow each other are on one net or in one part. The loop is one closed line through the middle of each pad: the shortest way along the copper between two parts, and a straight line between two pads of one part. If a pin has more pads, the pads with the smallest sum of distances count. If the loop has a capacitor with others in parallel, the one with the shortest loop counts.

| Rule | How it measures | Error | Incomplete, absent or none found |
|---|---|---|---|
| Length of the loop (`switching.loop_length`) | The length of this line, with the height of the vias. The note names the pads and the longest way. | About 1 µm for each way, and up to 7 µm for an arc | Incomplete if the copper does not connect the pads, if no capacitor of the loop is fitted, if a subject is not a pad, or if two pads that follow each other have neither the same net nor the same part. Also above 16 pins or 128 pads. |
| Layers of the loop (`switching.loop_layers`) | Counts the copper layers on this line. The places are the first via of each way. | 0 | The same |
| Area of the switch node (`switching.node_area`) | The copper area of the net on all layers: pads, tracks, vias and zones. Overlapping copper counts one time. | Usually below 0.02 mm². It grows with the length of the round edges. | Incomplete if the net is not completely routed or if a zone has no fill. The value is then a smaller limit, so it can fail but not pass. Not examined without a net, or with more than eight nets. |
| Distance of the feedback net (`switching.feedback_distance`) | The smallest distance from the feedback net to the switch node and to the area of the inductor. Copper with a ground plane between does not count. The fan-out of a part with both nets does not count. | 2 nm, or 1 µm at a curve. About 0.01 mm if the nearest place is seen through an opening of a plane. | None found if a plane hides all copper. Not applicable if the feedback net is a net of the inductor, because the converter then senses at its output. Incomplete if a net is not routed, or if the inductor has neither a courtyard nor shapes. Also if the plane has too many openings near the two nets: the note says this. |

**When a plane is between.** The straight line from one place to the other must stay above the copper of the ground plane, and the copper must go at least 0.1 mm past this line on each side. The clearance hole of one via or drilled pin is no opening if it is at most 4 mm long and 4 mm wide. The engine divides the copper of both nets into smaller and smaller pieces. It stops at a piece only if the copper of the plane is proved to be between all of its places and the other net, or if the piece is about 5 µm long. So it does not miss a narrow opening.

**Known limits**

- The length goes through the middle of each pad. A large thermal pad makes the loop longer than the real one.
- The shortest line is not the middle of the current in wide copper. It shows the size of the loop and not its inductance.
- The area of the switch node includes the area of the via holes, and the pads and rings on each layer.
- If the obligation does not name the ground net, each plane can hide the switch node. The result is then a range from the distance without planes to the distance with them, and the note asks for the name of the ground net.
- If two planes have openings at different places, the result is also a range.
- The fan-out of the inductor is that of the parts with its switch net.
