# Protection parts and filters

The subjects are the pins of one protection part, such as a TVS diode or a varistor. The pins of the connector have the role "serves". "The line" is the net of such a pin and of the protection part. If the obligation names no pin of the connector, the check uses all pins of each connector on these nets.

**Route.** It goes along the copper from the pin of the connector to the pad of the protection part. If they have different nets, the check looks for parts in series between them: up to three parts, each with only two nets. It adds the straight way across each part.

**Ground of the protection part.** It is the net with the role "reference". Without this role, it is the net of the part that the obligation does not name, with a zone or with the most pads.

**Circuit.** It is each other pad of the line, also that of a resistor from the line to ground, such as a pull-down. Not counted are the pads of each connector, of the protection part, of the parts in series, of a part with one pad (such as a test point), and of a second protection part or a capacitor from the line to ground. The engine knows these parts by the letters of the reference: J, P, CN, CON, CONN, USB or JST for a connector, C for a capacitor, and D, RV, VR, TVS, Z, ZD or GDT for a protection part.

**Copper that is not known.** The index cannot measure a zone without a fill, a hatched shape and the hole of a counterbore. If the net has such copper, the check is incomplete. For the distance to the connector, only copper near the route has an effect: it is not farther from the connector than the route is long, because other copper cannot make the route shorter. The size of a counterbore is not known, so it has an effect up to 3 mm farther. The same is true for the way to the ground via on its layer, but each ground zone on another layer needs its fill. Without a route, all copper of the net has an effect.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Distance to the connector (`protection.connector_distance`) | The length of the route from pad edge to pad edge. The value is the longest one of all pins of the connector. | 10 to 60 µm | Incomplete if no copper connects the two, and with copper near the route that is not known. The value is then the straight distance, so a FAIL is possible. A subject on a net without a pin of the connector is not compared. | Moves the part to the line (see below), if the distance with its error is then inside the limit |
| Order of the path (`protection.path_order`) | Counts the pads of the circuit that the route goes across before it comes to the protection part. | 0 | If the route is not complete, each pad of the circuit that the pin connects to counts. Incomplete if the net is not completely routed. | Moves the part to the line |
| Side branch (`protection.side_branch`) | For each pad of the circuit: finds the shortest path from the connector to it, and then the shortest way from this path to the pad of the protection part. The value is the longest of these ways. It is 0 if a trace of the path touches the pad. | 10 to 100 µm for a branch up to 20 mm. Up to 0.5 % of the length of a longer one. Half the width of an arc more if the branch starts there. | Not compared if a path has no copper. Incomplete if the net is not completely routed, or with more than 128 paths. Nothing examined without a circuit. | Moves the part to the line |
| Width of the copper (`protection.trace_width`) | The narrowest place of the route, and of the copper from the ground pad to the ground plane. All ways to all ground vias near the pad count together. | 0 for a trace. Some µm for filled copper and round corners. | Incomplete if one part of the way has no copper. The value is then the narrowest known place. | None |
| Distance to the ground via (`protection.ground_via_distance`) | The way along the copper of its own layer from each ground pad to the nearest via or plated hole that reaches a ground plane on another layer. It is 0 for a pad that is on the only ground plane itself, or that has such a hole. Pads with one number are one pin. The value is the longest one. | 10 to 60 µm | Absent if a pad has no way to such a via. Incomplete without an edge of the board, or if a ground zone on another layer or near the way has no fill. | Adds a via of 0.6 mm (hole 0.3 mm) and a track 0.25 mm or more beside the pad, if the place is free and above a ground plane |
| Coupling in a filter (`protection.filter_coupling`) | Counts the pieces of copper in the courtyard of a choke or a filter. Copper that touches, also through a via or a plated hole, is one piece. The wall of such a hole is copper on each of its layers, also without a ring there. The pins with the role "subject" are one side, and those with the role "serves" the other one. The line in the middle of the courtyard separates the two halves. | 0 | Incomplete if the obligation names the part and not its pins, if one net is on both sides, if the pins are not in two halves, and with a zone without a fill or a text on copper in the area. Not compared without a courtyard and drawings. | None. The planes need another outline. |

**The fix "moves the part to the line".** It is only for a part with one pad on the line, and with all other pads on ground. The engine looks at 64 places on the line, each 0.25 mm farther from the connector, up to the first pad of the circuit. The middle of the pad goes to the middle of the trace. The place must be free on the side of the part, and the ground pad must get its own via on a ground plane. There is no fix if the line is in two pieces without this pad, for example if two tracks end at its two sides. The result has the value that the rule gives after these edits, for each angle of the part. The old branch then stays without a function: a person can delete it. Fill the zones again after the edit.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Distance to the connector, width of the copper | Known copper connects each pin of the connector to the protection part, also through parts in series with two nets. No unknown copper is near the route. |
| Order of the path, side branch | The line is completely routed, and all of its copper is known. |
| Distance to the ground via | The ground net is known, the board has an edge, and each ground zone on another layer or near the way has a fill. |
| Coupling in a filter | The pins of the two sides are in two halves of the part and on different nets. All copper in the area is known and fits into the memory of the check: if not, there is no count and no `fail`. |

**Known limits**

- A pin that reaches the circuit before the branch to the protection part fails two rules: the side branch is then long too.
- The branch starts at the middle line of the trace, not at its edge. The pad of the connector is a part of the path.
- A part with more than two nets, such as a common-mode choke, is not in series for the route. Then no route is found, and the checks are incomplete. Name the pins behind the choke as the pins of the connector.
- Width: the smallest spoke of a thermal relief counts as one way. The copper of a via around its hole counts too: a via cannot carry more than its own ring.
- Coupling: two planes on different layers without a via in the area are two pieces, also if a via connects them at another place.
- Coupling: a trace of a pin without a side can go out of the area to its nearest edge, if no track of it turns more than 45 degrees away from the shortest way. Each other copper of this net counts.
- Ground via: the ring of a via or pin in a plane of another net is no ground plane. A plane needs filled copper of a zone.
- On a line with filled copper on four layers and more than 90 pins, the first check of the side branch needs some seconds. A usual line needs some milliseconds.
