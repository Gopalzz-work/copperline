# Clocks, resets and sensitive inputs

The subject is a net, or a pin or a piece of copper on it. "The trace" is all tracks, vias, zones and copper shapes of this net. A part as a subject is not compared, because it has more nets: the note asks for the name of the net. The check is incomplete if the net is not completely routed. No rule of this group has a fix, because a better place for a trace needs a router.

| Rule | How it measures | Error | Incomplete, absent or none found |
|---|---|---|---|
| Clock to the board edge, reset to the board edge (`critical.clock_edge_distance`, `critical.reset_edge_distance`) | The smallest distance from the trace to an edge or cutout. It is 0 for copper outside the board. Pads do not count, but the note names a pad that is nearer. | 2 nm, or 1 µm at a curve | Not examined without an edge. Incomplete if the edge is not closed. |
| Layers (`critical.layers`) | Counts the copper layers with a track, a zone or a shape of the net. Vias and pads alone do not count. With more nets, the value is that of the net with the most layers. | 0 | Incomplete if a zone has no fill |
| Spacing (`critical.spacing`) | The smallest distance from the net, with its pads, to another signal on the same layer. The fan-out of a part with both nets does not count: its pads, and the trace from such a pad for as long as its distance to the other net grows. | 5 nm, or 1 µm at a curve | None found without another signal on the same layer |
| Gaps in the guard ring (`critical.guard_ring_gaps`) | For each layer with copper of the input: the shortest way to close the ring, and the number of gaps on this way. Then copper of the guard net is completely around the input. An input without a ring on a layer is one gap, and the check is then also incomplete. So a limit of 0 gives a `fail`, and a larger limit never gives a `pass` without a ring. The value is the sum of all layers. | 0 | Incomplete if the guard net has a zone without a fill on this layer, if the two nets touch, if a layer has no ring, or above 64 gaps |

**Known limits**

- Spacing: without a ground net in the obligation, no net is a supply net, so supply nets count as signals. The note says so.
- Spacing: the fan-out is followed in steps of 0.025 mm. A shorter part of a trace where the distance does not grow does not end the fan-out. A teardrop at such a pad belongs to the fan-out.
- Guard ring: a pad with a hole and a via have copper on all layers, so they need a ring on each layer.
- Guard ring: with two or more gaps that together take more than half of the view from the input, there is no ring, and the value is one gap for this layer. The view starts at the middle of the box around all copper of the input on this layer, so the order in the file has no effect.
- Guard ring: with more rings around the input, the shortest way can go from one ring to the next one. A longer way with fewer gaps does not count.
- Guard ring: if the guard net is the ground net of a large board, a check needs about 10 ms for each layer.
