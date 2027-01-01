# Protection parts and filters

The subjects are the pins of one protection part, such as a TVS diode or a varistor. The pins of the connector have the role "serves". "The line" is the net of such a pin and of the protection part. If the obligation names no pin of the connector, the check uses all pins of each connector on these nets.

**Route.** It goes along the copper from the pin of the connector to the pad of the protection part. If they have different nets, the check looks for parts in series between them: up to three parts, each with only two nets. It adds the straight way across each part, with the way across its two pads.

A pad without a net does not count. A part with more than two nets can carry two lines, such as a common-mode choke, a resistor pack or a filter. The board file does not show which pins belong together. So if such a part has a net of the protection part, the way through it is not known: the four rules with a route are not checked and have no value. Name the pins behind this part as the pins of the connector.

**One way.** The four rules with a route have a result only if the line has exactly one way through the parts. The board file does not say which pins of a part are connected. So each fitted part can connect all of its nets here: also a relay, a switch, a transistor, a chip, a choke, a capacitor, a diode and another connector. For each part in series of the route, the check looks for a way from the pin of the connector to the protection part without this part. If there is such a way, the four rules are not checked and have no value, and the note names the parts of this way. This uses only the nets, so it is also true if copper is missing.

These nets and parts are no part of another way:

| Exception | Condition | Why |
|---|---|---|
| Ground | The net with the role "reference", and the ground of the protection part | A pulse that comes to ground goes back to its source there. It does not go on to the protected line. Almost each part has a pin on ground, so without this exception no board has a result. |
| A supply, as defined in `layout_obligation.h` | It is no net of the route: neither the protected line nor a net between two parts in series. Each part in series of the route always conducts: a resistor, a choke with two nets, a ferrite bead or a fuse (letters R, L, FB, F). And the part between the line and the supply only holds the line there: a resistor, a capacitor, a chip (R, C, U, IC), or a diode part (D) with exactly three nets: the line, the supply and ground. | The capacitor of the supply takes a pulse to ground. The route itself is a real way, because all of its parts conduct. Two pull-ups, or two chips with the same supply, are on most lines. |
| The connector of the pin, and the protection part | Always | The route starts at the one and ends at the other. |
| A part that is not fitted | Always | It connects nothing. |

So a supply is a part of another way if the route goes through a capacitor or a diode, or if a diode with two nets or a transistor connects the line to the supply.

*Why this gives no wrong `pass`.* A real way goes from net to net, and each step is through one fitted part. The check looks at each such step, without a limit for their number. So if the line can go around a part of the route, the check finds this way, except through the nets and parts in the table. If it finds none, the line must go through each part of the route, and each of these parts has only two nets. So the route is the way of the line. A way that the board does not use, for example through a chip, also makes the rule `not_checked`: this is safe, but a result is lost.

*What to do.* Name the pin of the last part in series before the protection part as the pin of the connector. The route then starts there.

**Edge of a trace.** For the order of the path and the side branch, a pad touches a trace, straight or an arc, if no space is between them. A trace counts from the place where the route comes to it up to the place where the route leaves it. A pad that touches the ring of a via on the route counts too, also if the route changes its layer or leaves the trace there, because the pulse comes to both at the same time. In these cases the error does not decide it, and the pad counts as a half with an error of a half. So a limit between the two numbers is not checked:

- The pad is less than 1 µm beside the trace. For an arc, the error of the straight lines in its place adds to this, and it is usually below 2 µm.
- The pad starts less than 0.05 mm before or behind the place where the route leaves the trace.
- The pad is behind the place where the route comes to the trace, by not more than the width of the trace. This is the outer side of a corner.
- The route goes across the trace with an angle between 26 and 60 degrees. With a smaller angle it goes along the trace, and with a larger one the trace does not count.

**Ground of the protection part.** It is the net with the role "reference". Without this role, it is the net of the part that the obligation does not name, with a zone or with the most pads.

**Circuit.** It is each other pad of the line, on the net of the connector, on that of the protection part and on each net between them, also that of a resistor from the line to ground, such as a pull-down. Not counted are the pads of each connector, of the protection part, of the parts in series, of a part with one pad (such as a test point), and of a second protection part or a capacitor from the line to ground. A part that is not fitted is no part of the circuit, and no route goes through it. The engine knows these parts by the letters of the reference: J, P, CN, CON, CONN, USB or JST for a connector, C for a capacitor, and D, RV, VR, TVS, Z, ZD or GDT for a protection part.

**Copper that is not known.** The index cannot measure a hatched shape and the hole of a counterbore. If the net has such copper, the check is incomplete. For the distance to the connector, only copper near the route has an effect: it is not farther from the connector than the route is long, because other copper cannot make the route shorter. The size of a counterbore is not known, so it has an effect up to 3 mm farther. The same is true for a hatched shape near the way to the ground via. A counterbore in the ground net has an effect on this way at each distance, because it can divide the plane. The order of the path, the side branch and the width use the line on the complete board, so unknown copper of the line also counts far away. Without a route, all copper of the net has an effect.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Distance to the connector (`protection.connector_distance`) | The length of the route from pad edge to pad edge. The value is the longest one of all pins of the connector. | 10 to 60 µm | Incomplete if no copper connects the two, and with copper near the route that is not known. The value is then the straight distance, so a FAIL is possible. A subject on a net without a pin of the connector is not compared. | Moves the part to the line (see below), if the distance with its error is then inside the limit |
| Order of the path (`protection.path_order`) | Counts the pads of the circuit that the route goes across before it comes to the protection part. A pad that touches a trace of the route also counts, if it is before the place where the route leaves this trace: see "Edge of a trace". | 0, or a half for each pad that the error does not decide | If the route is not complete, each pad of the circuit that the pin connects to counts. Incomplete if the net is not completely routed. | Moves the part to the line |
| Side branch (`protection.side_branch`) | For each pad of the circuit, on each net of the route: finds the shortest path from the connector to it, and then the shortest way from this path to the pad of the protection part. The value is the longest of these ways. It is 0 if a trace of the path touches the pad. If the circuit is on a net before a part in series, the way goes on across this part, with the straight distance between its pads. | 10 to 100 µm for a branch up to 20 mm. Up to 0.5 % of the length of a longer one. Half the width of an arc more if the branch starts there. | Not compared if a path has no copper. Incomplete if the net is not completely routed, or with more than 128 paths on one net. Nothing examined without a circuit. | Moves the part to the line |
| Width of the copper (`protection.trace_width`) | The narrowest place of the route, and of the copper from the ground pad to the ground plane. All ways to all ground vias near the pad count together. | 0 for a trace. Some µm for filled copper and round corners. | Incomplete if one part of the way has no copper. The value is then the narrowest known place. | None |
| Distance to the ground via (`protection.ground_via_distance`) | The way along the copper of its own layer from each ground pad to the nearest via or plated hole that reaches a ground plane on another layer. It is 0 for a pad that is on the only ground plane itself, or that has such a hole. Pads with one number are one pin. The value is the longest one. | 10 to 60 µm | Absent if a pad has no way to such a via. Incomplete without an edge of the board. | Adds a via of 0.6 mm (hole 0.3 mm) and a track 0.25 mm or more beside the pad, if the place is free and above a ground plane |
| Coupling in a filter (`protection.filter_coupling`) | Counts the pieces of copper in the courtyard of a choke or a filter. Copper that touches, also through a via or a plated hole, is one piece. The wall of such a hole is copper on each of its layers, also without a ring there. The pins with the role "subject" are one side, and those with the role "serves" the other one. The line in the middle of the courtyard separates the two halves. | 0 | Incomplete if the obligation names the part and not its pins, if one net is on both sides, if the pins are not in two halves, and with a hatched drawing or a text on copper in the area. Not compared without a courtyard and drawings. | None. The planes need another outline. |

**The fix "moves the part to the line".** It is only for a part with one pad on the line, and with all other pads on ground. The engine looks at 64 places on the line, each 0.25 mm farther from the connector, up to the first pad of the circuit. The middle of the pad goes to the middle of the trace. The place must be free on the side of the part, and the ground pad must get its own via on a ground plane. There is no fix if the line is in two pieces without this pad, for example if two tracks end at its two sides. The result has the value that the rule gives after these edits, for each angle of the part. The old branch then stays without a function: a person can delete it. Fill the zones again after the edit.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Distance to the connector, width of the copper | Known copper connects each pin of the connector to the protection part, also through parts in series with two nets, and there is only one way. For the distance, no unknown copper is near the route. For the width, the line has no unknown copper on the complete board. |
| Order of the path, side branch | The line is completely routed, all of its copper is known, and there is only one way. |
| Distance to the ground via | The ground net is known, and the board has an edge. |
| Coupling in a filter | The pins of the two sides are in two halves of the part and on different nets. All copper in the area is known and fits into the memory of the check: if not, there is no count and no `fail`. |

**Known limits**

- A pin that reaches the circuit before the branch to the protection part fails two rules: the side branch is then long too.
- The branch starts at the middle line of the trace, not at its edge. The pad of the connector is a part of the path.
- A capacitor across a part in series, such as one beside a fuse, is another way. A chip with a pin on each side of the fuse, such as a charger, is one too. The rules are then not checked.
- Width: the smallest spoke of a thermal relief counts as one way. The copper of a via around its hole counts too: a via cannot carry more than its own ring.
- Coupling: two planes on different layers without a via in the area are two pieces, also if a via connects them at another place.
- Coupling: a trace of a pin without a side can go out of the area to its nearest edge, if no track of it turns more than 45 degrees away from the shortest way. Each other copper of this net counts.
- Ground via: the ring of a via or pin in a plane of another net is no ground plane. A plane needs filled copper of a zone that is not completely beneath rings and pads: see [Copper of a plane](../layout-measurements.md#words).
- On a line with filled copper on four layers and more than 90 pins, the first check of the side branch needs some seconds. A usual line needs some milliseconds.
