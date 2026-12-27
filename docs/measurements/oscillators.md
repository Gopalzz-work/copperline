# Oscillators

The subjects are the crystal or the oscillator module, its load capacitors and series resistors, and its nets. "The oscillator copper" is all pads of these parts, and all tracks, vias, zones and copper shapes of these nets. The output of a module has the role "serves" and is not part of this copper.

**For all rules about the copper.** The check is incomplete if a net of the oscillator is not completely routed, and if a part has a net that the obligation does not name. The ground net, a supply net and a net without another pad need no name. But a net with a track, a via, a zone or a shape needs its name, also without another pad, because its copper belongs to the oscillator. If the obligation does not name the ground net, a net with a power pin needs no name.

**Ground plane.** The definition is: the nearest plane of the ground net on another layer, counted from the side with the parts. Only a plane layer with filled copper of this net counts. If the filled copper of the ground net is beneath the oscillator, or nearer to it than the filled copper of all other nets, this layer is the ground plane. So a plane with an opening beneath the oscillator counts too, and the four rules then find its opening. If the plane of another net is beneath the oscillator on the nearest layer, and a farther layer has the ground plane beneath it, the definition does not say which of the two layers counts. The four rules are then `not_checked`, and the note names both layers. The maintainer decided this on 2026-12-27. A person must examine such a board. The engine does the same if the ground copper on the nearest layer is only in a far corner of the board, which is usual for a board with a power layer. The reviewers accept this, but it is no decision of the maintainer. The shape of the ground copper beside the oscillator has no effect on this: two areas, a frame and an L-shape have the same result. Vias, traces and drawn shapes of this net are no plane. If a ground zone near the oscillator has no fill on any of its layers, or if it is not known that such a layer is a plane layer, the four rules about the plane are incomplete, without a value. Parts on both sides of the board also make them incomplete.

**Copper far away.** A zone without a fill, a hatched drawing or a counterbore of the ground net counts up to these distances from the oscillator: 5 mm for the gaps and for the signals beneath, and 10 mm for the plane edge. If the plane edge is farther away than this, it counts on the complete board.

**Between the pads.** The area beneath a part is the area inside a rubber band around all its pads.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Distance to the chip (`oscillator.chip_distance`) | For each pad: the straight distance to the nearest pin of the chip on the same net. Without such a pin, the pin at the other end of a resistor with two pads. The value is the longest of these. A resistor across the crystal, to ground or to a supply is not in series. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance) | Incomplete if the obligation names no chip, or if a pad has no pin of the chip | Moves the part with the longest distance to a free place. Only if all other parts are good. |
| Other side (`oscillator.other_side`) | Counts the parts that are not on the side of the chip. | 0 | Incomplete if two chips are on different sides | None |
| Distance to the board edge (`oscillator.board_edge_distance`) | The smallest distance from the copper to an edge or cutout. It is 0 for copper outside the board. | 0 along an axis, 2 nm, or 1 µm for each object with a curve: see [error of a distance](../layout-measurements.md#error-of-a-distance) | Not examined without an edge. Incomplete if the edge is not closed. | Moves the part with the nearest pad to the nearest good place. Only if all other copper is good, thus usually only before the routing. |
| Distance to the plane edge (`oscillator.plane_edge_distance`) | The smallest distance from the copper to the edge of the ground plane, a split or a slot. The hole around one via or one pad is no edge if no two points of it are more than 4 mm apart: see "Clearance hole" in [layout measurements](../layout-measurements.md#words). The opening around a pad of the ground, such as a thermal relief, is no edge. It is 0 if a part of the copper is not above the plane. | About 2 µm | Absent without a ground plane on another layer. Incomplete without an edge of the board, or if a ground zone has no fill. | None |
| Distance to connectors (`oscillator.connector_distance`) | The smallest distance from the copper to the area of each connector. | 1 to 2 µm | None found without a connector. A connector without a courtyard and a drawing is not compared, and the check is incomplete. The note names parts such as X1 that the obligation does not list. | Moves the part with the nearest pad away. The same conditions as for the board edge. |
| Gaps in the ground plane (`oscillator.ground_gaps`) | Counts the openings of the plane beneath the copper and between the pads. The area around the plane counts one time. No plane is one gap. An opening that only touches the copper (less than 0.5 µm) does not count. | 0 | Incomplete above 64 gaps, without an edge of the board, or if a ground zone has no fill | None |
| Signals beneath (`oscillator.signals_beneath`) | Counts the nets with copper beneath the oscillator, on each layer from the oscillator to its ground plane. Both layers are included. Without a plane, all layers. | 0 | Incomplete if a signal has a zone without a fill there | None |
| Distance to other signals (`oscillator.signal_distance`) | The smallest distance to another signal on the same layers. It is 0 for a signal beneath or between the pads. The fan-out of the chip does not count. | The same, or 5 nm where the fan-out ends: see [error of a distance](../layout-measurements.md#error-of-a-distance) | None found without another signal | None |

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Distance to the chip | Each net of the oscillator has a name in the obligation, and each pad has a pin of the chip. Only pads count, so a zone without a fill and a drawing have no effect. |
| Other side | All chips are on one side. Copper has no effect. |
| Distance to the board edge, to connectors and to other signals | The nets of the oscillator are completely routed and have names in the obligation. The edge is closed, and each connector has a courtyard or a drawing. |
| Distance to the plane edge, gaps in the ground plane | The same. The parts are on one side, the obligation names the ground net, each ground zone has a fill, and it is known which layer is the nearest ground plane. |
| Signals beneath | The same, and no other net has a zone without a fill there. |

**Known limits**

- A signal beneath the oscillator gives two findings at the same place: "signals beneath", and "distance to other signals" with 0 mm. The definitions require both, and both stay. The maintainer decided this on 2026-12-27.
- "The chip" for the fan-out is each other part on a net of the oscillator, because the obligation does not always name the chip.
- The fan-out is followed in steps of 0.025 mm. A shorter part of a trace where the distance does not grow does not end the fan-out.
- A move does not move the traces. The prediction is exact for the moved pads and for all copper that stays.
