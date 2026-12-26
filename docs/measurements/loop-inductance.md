# Inductance of a decoupling loop

Rule: `decoupling.loop_inductance`. The subject is one or more capacitors or their pads. The role "serves" has the supply pin, and the reference is the ground net. With more capacitors the value is that of the worst one.

**The loop.** It goes from the supply pin along the copper to the capacitor, straight through the capacitor, and along the copper back to the ground pin of the same IC that is the nearest to the capacitor. A straight line at the surface of the board closes it between the two pins of the IC. It goes through the middle of each pad. The inductance of the capacitor itself (its ESL) and that inside the IC are not included.

**How it measures.** The engine calculates two bounds. The value is the middle, and the error is a half of the difference. So a check passes only if the upper bound is in the limit, and fails only if the lower bound is above it. Else it is not checked.

- *Upper bound.* The current in a loop takes the ways with the smallest magnetic energy. Each other possible current has more energy, so its inductance is an upper bound. The engine uses two possible ways for each net: the shortest way along the copper, and the way through the nearest vias to a plane. The current of a pad or a via gets wider by 45 degrees on each side, up to the edge of the copper. A plane of one of the two nets is a mirror for the field. The mutual inductance of all pieces counts, also that with their images in the plane. The way in a plane is only on its copper. The smallest result counts.
- *Openings of the plane.* An opening or an edge of the plane below the way adds to the upper bound. The engine finds each place where the way crosses the outline of the plane, so also a gap of 0.05 mm counts. If the current goes through vias from one plane to another one, it also flows in both planes between these vias. The openings of the two planes on this line add to the upper bound too, for each two vias with opposite currents. This model needs wide planes: see "Vias between two planes". An opening counts as the rectangle around its part that is less than 3 mm from the way. The current goes around it on the better side, or between two openings. A plane is no mirror for a way that crosses a gap which goes farther than 3 mm on both sides, or that goes from one piece of the plane to another one.
- *Lower bound.* All current must go through some pieces of the copper: the trace from a pad to its only via, this via, and the two parts. The bound is the energy of the field in a thin slice around each of these pieces. A layer with copper of the two nets less than 3 mm to the side counts there as a complete plane. So an opening of the plane that is smaller does not make the lower bound larger.

Only the copper of the two nets counts. Other copper can only make the inductance smaller.

**The copper it reads.** The engine first reads only the copper of the two nets in a rectangle around the pads and their nearest vias, with 5.5 mm more on each side. A way that can leave this area, or that comes near its edge, does not count there. Then the engine tries again with 11 mm, and at last with the complete nets. So the lower bound is never larger than with the complete nets. The upper bound can be larger or smaller than with the complete nets. For vias between two planes, the edge of the area that it reads counts as an edge of the planes, unless the planes go on there.

**Vias between two planes.** The current between vias that connect to two planes has a closed formula only if the planes are large. So the engine uses it only if both planes satisfy these conditions. Else the upper bound has only the copper of the planes up to 3 mm on each side of the straight way. This bound is much higher, so the check then often is not checked:

- The nearest edge, split or opening with a radius of more than 2 mm is at least as far from each via as the largest distance D between two of these vias. This edge adds up to 0.85 (D / distance)² to the factor 2 ln(D / radius) of each two vias.
- Each smaller opening adds 1.5 r² D² / ((a − r)² (b − r)² (1 − 1/t²)) to this factor. r is the radius of the circle around the opening, and a and b are the distances of its middle from the two vias. t is the distance to the next opening divided by the sum of both radii, or the distance to the next via divided by r. It must be at least 1.05. The own holes of the vias up to 1 mm are part of the formula.

The lower bound does not use the planes in this way. It can still give a `fail`.

| Distance of the edge / D | Exact calculation adds | The engine adds |
|---|---|---|
| 0.5 | 2.607 | no value |
| 0.75 | 1.297 | no value |
| 1 | 0.767 | 0.850 |
| 1.5 | 0.356 | 0.378 |
| 2 | 0.204 | 0.213 |
| 3 | 0.092 | 0.094 |

The exact calculation is a separate Python program with the images of the two vias in the edges of a rectangle. For the openings, a second Python program solved the field of a sheet with random round openings, 30 sheets with up to 59 openings. Its result was at most 0.68 of the value that the engine adds. Two planes with a width of 7 mm and vias at a distance of 50 mm show why the condition is necessary. The formula for large planes gives 2.5 nH. The calculation with the images gives 10.4 nH, and a third one with a sheet of elements of 1 mm gives 8.5 nH. The upper bound of the engine is 12.5 nH there.

**A board without a stackup.** Without a stackup in the board file, KiCad and the engine know only the thickness of the board, and not the heights of the copper layers. Then the lower bound is for the smallest possible heights (0.05 mm between two layers, copper of 70 µm), and the upper bound is for the largest ones (all other sheets 0.05 mm, copper of 17.5 µm). On a board with two layers, the thickness of the board gives the height with an error of 0.1 mm. The note says that the stackup is missing. With more than two layers the bounds are often far apart, and the check is then not checked. Put the stackup into the board to get a better result.

**Error.** Usually ±20 % to ±40 % of the value. It is up to ±60 % above an opening of some millimetres, and on a board without a stackup. Above a gap through all of the plane it is up to ±90 %. It is also larger if the current can use more ways in parallel. The upper bound includes 5 % for the model above a plane, 15 % for vias between two planes, and 30 % of the effect of an opening.

**No result.** The check is incomplete if the copper does not connect the pads, if a zone of the two nets in the area that it reads has no fill, if a capacitor is not fitted or is not between the two nets, if the IC has no ground pin, or if the obligation names no pin or no ground net. It is also incomplete if a way has too many pieces, and if the two bounds do not agree.

**The fix.** The engine searches it only for a value above the limit. It starts with the side that has the larger part of the inductance, and changes the other side only if the limit is still not met.

- If the pad has its own via at the end of one or two tracks, the fix moves this via to a free place 0.25 mm beside the pad, adds a track of the width of the pad (at most 0.5 mm), and deletes the old tracks.
- If the pad has no own via, or other copper uses the via, the fix adds a via of 0.6 mm with a hole of 0.3 mm and a track. The other copper stays. A locked via or track also stays, and so does a via that is not through all layers or is larger than 0.6 mm.
- An area of a zone uses the via if it touches the via or its tracks, and has no connection with the pad after the move. This applies to each layer, also to a small area on a plane layer. If the area has another via, or if the via is still in it at the new place, the fix can move the via.
- The via must reach a plane layer: copper of the net on at least 25 % of the board area.
- Each step must make the upper bound smaller by 3 %. All steps together must meet the limit, or make it smaller by more than 10 %. Else there is no fix.

The prediction is the same calculation with the new copper. In the tests the applied fix has the predicted value (±0.0001 nH).

**Comparison: closed formulas.** The energy of the pieces alone, without the added percents.

| Case | Engine | Formula |
|---|---|---|
| Rectangle 10 mm × 5 mm, round wire, radius 0.1 mm | 20.69 nH | 20.61 nH |
| Rectangle 20 mm × 8 mm, flat wire 0.5 mm wide | 42.18 nH | 42.08 nH |
| Rectangle 5 mm × 2 mm, round wire, radius 0.075 mm | 8.13 nH | 8.07 nH |
| Two vias and a wire of 6 mm, 0.2 mm above a plane, radius 0.05 mm | 2.584 nH | 2.556 nH |
| The same, 1 mm above a plane, radius 0.15 mm | 3.650 nH | 3.589 nH |
| The same, 1.5 mm above a plane, radius 0.15 mm | 4.594 nH | 4.534 nH |

**Comparison: field in two dimensions.** A separate Python program (boundary elements) calculates the field across a long trace.

| Trace above a plane: width / thickness / height | Engine | Python |
|---|---|---|
| 0.2 / 0.035 / 0.2 mm | 0.3833 nH/mm | 0.3834 nH/mm |
| 0.3 / 0.035 / 0.2 mm | 0.3219 nH/mm | 0.3221 nH/mm |
| 1.0 / 0.035 / 0.2 mm | 0.1594 nH/mm | 0.1597 nH/mm |
| 0.2 / 0.035 / 1.5 mm | 0.7670 nH/mm | 0.7678 nH/mm |

| Two flat traces without a plane: widths, distance down, to the side | Engine (upper) | Python |
|---|---|---|
| 0.3 and 6 mm, 0.226 mm, 0 mm | 0.609 nH/mm | 0.315 nH/mm |
| 1 and 3 mm, 0.2 mm, 0 mm | 0.301 nH/mm | 0.140 nH/mm |
| 2 and 2 mm, 1.535 mm, 0 mm | 0.513 nH/mm | 0.492 nH/mm |
| 0.3 and 0.3 mm, 0.2 mm, 0 mm | 0.452 nH/mm | 0.381 nH/mm |
| 0.3 and 0.3 mm, 1.535 mm, 0 mm | 1.166 nH/mm | 1.131 nH/mm |
| 1 and 1 mm, 0 mm, 1.2 mm | 0.623 nH/mm | 0.477 nH/mm |

For eight openings in the plane, the engine and Python differ by not more than 0.001 nH/mm. For 216 random traces above a plane with one to three openings, the upper bound was never below the Python result. It is usually 1.18 times this result, in 90 % of the cases less than 1.7 times, and at most 4.9 times (a trace of 2 mm at the side of an opening). For 400 random traces above a plane the lower bound is at most 0.9994 of the Python result, and usually 0.83 of it. For 200 random traces without a plane it is at most 0.88.

**Comparison: openings.** A trace of 40 mm with a via at each end. For an opening on one plane, a third Python program calculates the field of a thin plane with an opening in three dimensions. The other rows are 40 mm of the result in two dimensions. The Python numbers do not include the parts and the vias, which add about 1 nH.

| Width of the trace, distance to the plane, opening below it | Lower bound | Python | Upper bound |
|---|---|---|---|
| 0.3 mm, 0.2 mm, closed plane | 13.18 nH | 12.88 nH | 14.54 nH |
| 0.3 mm, 0.2 mm, from −0.76 mm to 0.76 mm | 13.18 nH | 24.27 nH | 29.31 nH |
| 0.3 mm, 0.2 mm, from −2.9 mm to 2.9 mm | 13.18 nH | 36.31 nH | 44.28 nH |
| 0.3 mm, 0.2 mm, from −3.5 mm to 3.5 mm | 28.63 nH | 38.30 nH | 56.59 nH |
| 0.2 mm, 0.2 mm, from −1 mm to 2.5 mm | 15.53 nH | 32.07 nH | 39.06 nH |
| 1 mm, 0.2 mm, from 0.1 mm to 1.5 mm | 6.78 nH | 7.86 nH | 11.37 nH |
| 0.3 mm, 1.28 mm, from −2.5 mm to 2.5 mm | 26.27 nH | 33.78 nH | 39.98 nH |
| 0.3 mm, 0.2 mm, copper only from −0.15 mm to 0.15 mm | 13.18 nH | 16.15 nH | 20.96 nH |
| 1 mm, 1.28 mm, copper only from −0.1 mm to 0.1 mm | 17.54 nH | 39.26 nH | 45.00 nH |

A slot across a trace, 0.2 mm above the plane:

| Slot | Python adds | The upper bound adds |
|---|---|---|
| 0.2 mm × 5 mm, at 90 degrees to the trace | 0.57 nH | 1.48 nH |
| The same, turned by 45 degrees | 0.51 nH | 3.36 nH |
| 0.05 mm × 4 mm, at 90 degrees | 0.31 nH | 1.11 nH to 1.26 nH |
| 0.2 mm × 76 mm, at 90 degrees | 6.54 nH | 31.37 nH |

**Comparison: complete loops.** A second Python program divides the copper into small pieces in three dimensions. Its own error is about 2 % to 3 %. The IC and the capacitor are 4 mm apart, with 0.2 mm to the plane.

| Layout | Lower bound | Python | Upper bound |
|---|---|---|---|
| Vias beside the pads | 1.40 nH | 2.13 nH | 2.17 nH |
| Ground trace of 2 mm to the via | 1.81 nH | 2.60 nH | 2.62 nH |
| Hole of 0.8 mm in the plane below the trace | 1.40 nH | 2.31 nH | 2.45 nH |
| The same hole, 0.5 mm to the side | 1.40 nH | 2.16 nH | 2.22 nH |
| The same hole, 0.8 mm to the side | 1.40 nH | 2.13 nH | 2.18 nH |
| Hole of 0.44 mm below the trace | 1.40 nH | 2.18 nH | 2.24 nH |
| Edge of the plane below the trace | 1.40 nH | 2.34 nH | 2.65 nH |
| Trace 0.4 mm inside the edge | 1.40 nH | 2.15 nH | 2.22 nH |
| Trace 0.4 mm outside the edge | 1.40 nH | 3.21 nH | 4.94 nH |
| No plane, ground trace on the top | 3.47 nH | 4.56 nH | 4.82 nH |
| Plane and ground trace on the top | 1.20 nH | 1.98 nH | 2.17 nH |
| Supply only through a plane | 0.69 nH | 2.06 nH | 2.37 nH |
| Supply through a plane and a trace | 0.37 nH | 1.43 nH | 2.20 nH |

In all 13 layouts the Python result is between the two bounds. On 2400 random boards (traces of 1.5 mm to 40 mm, up to two planes, holes) the upper bound was always at least 1.11 times the lower one.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition, for `decoupling.loop_inductance`: known copper of the two nets makes one closed loop, each zone of the two nets in the area that it reads has a fill, and the two bounds agree. For a `pass`, each piece of the upper bound is in its model: a trace above a plane or without one, a gap with its two sides, or vias between two planes that satisfy the conditions above.

**Known limits**

- The upper bound uses one way for each net. If two ways carry the current in parallel, it can be about 1.5 times too high, and for two equal traces 2 times.
- The upper bound for a gap at an angle to the way, and for a long gap, can be some nanohenries too high. The lower bound does not contain the effect of an opening of less than 3 mm to one of the sides. If the limit is between the two bounds, the check is not checked.
- A plane is no mirror for a piece of the way that crosses more than 64 openings, or an opening with a very complex outline (more than 1024 triangles). The upper bound is then the one without this plane.
- Copper of less than 25 mm² on a layer is no mirror. For wide copper above wide copper without such a mirror, the upper bound can be 2 to 3 times too high.
- A capacitor near a large pad, such as the thermal pad of an IC, gets a loop to the middle of this pad. This is longer than the real one.
- For each net, the pads with the smallest straight distance count, and not those with the smallest inductance.
- The prediction of a fix uses the zone fill of now. After the move KiCad must fill the zones again: the clearance hole of the new via then exists, and that of the old via does not. This is not in the prediction.
- One check needs about 5 ms on a board with 500 parts. The search for a fix needs 0.1 s to 0.4 s. On a board with 1100 parts and 10 layers it needed 1 s to 4 s. A loop that needs the complete nets takes 0.3 s for the first one.
