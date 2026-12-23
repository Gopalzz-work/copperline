# Inductance of a decoupling loop

Rule: `decoupling.loop_inductance`. The subject is one or more capacitors or their pads. The role "serves" has the supply pin, and the reference is the ground net. With more capacitors the value is that of the worst one.

**The loop.** It goes from the supply pin along the copper to the capacitor, straight through the capacitor, and along the copper back to the ground pin of the same IC that is the nearest to the capacitor. A straight line at the surface of the board closes it between the two pins of the IC. It goes through the middle of each pad. The inductance of the capacitor itself (its ESL) and that inside the IC are not included.

**How it measures.** The engine calculates two bounds. The value is the middle, and the error is a half of the difference. So a check passes only if the upper bound is in the limit, and fails only if the lower bound is above it. Else it is not checked.

- *Upper bound.* The current in a loop takes the ways with the smallest magnetic energy. Each other possible current has more energy, so its inductance is an upper bound. The engine uses two possible ways for each net: the shortest way along the copper, and the way through the nearest vias to a plane. The current of a pad or a via gets wider by 45 degrees on each side, up to the edge of the copper. A plane of one of the two nets is a mirror for the field. The mutual inductance of all pieces counts, also that with their images in the plane. An opening or an edge of the plane below the way adds inductance. The smallest result counts.
- *Lower bound.* All current must go through some pieces of the copper: the trace from a pad to its only via, this via, and the two parts. The bound is the energy of the field in a thin slice around each of these pieces.

Only the copper of the two nets counts. Other copper can only make the inductance smaller.

**Error.** Usually ±20 % to ±40 % of the value. It is larger if the current can use more ways in parallel. The upper bound includes 5 % for the model above a plane, 15 % for vias between two planes, and 30 % of the effect of an opening.

**No result.** The check is incomplete if the copper does not connect the pads, if a zone of the two nets has no fill, if a capacitor is not fitted or is not between the two nets, if the IC has no ground pin, or if the obligation names no pin or no ground net. It is also incomplete if a way has too many pieces, and if the two bounds do not agree.

**The fix.** The engine searches it only for a value above the limit. It starts with the side that has the larger part of the inductance, and changes the other side only if the limit is still not met.

- If the pad has its own via at the end of one or two tracks, the fix moves this via to a free place 0.25 mm beside the pad, adds a track of the width of the pad (at most 0.5 mm), and deletes the old tracks.
- If the pad has no own via, or other copper uses the via, the fix adds a via of 0.6 mm with a hole of 0.3 mm and a track. The other copper stays. A locked via or track also stays.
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

For eight openings in the plane, the engine and Python differ by not more than 0.001 nH/mm. For 400 random traces above a plane the lower bound is at most 0.9994 of the Python result, and usually 0.83 of it. For 200 random traces without a plane it is at most 0.88.

**Comparison: complete loops.** A second Python program divides the copper into small pieces in three dimensions. Its own error is about 2 % to 3 %. The IC and the capacitor are 4 mm apart, with 0.2 mm to the plane.

| Layout | Lower bound | Python | Upper bound |
|---|---|---|---|
| Vias beside the pads | 1.40 nH | 2.13 nH | 2.17 nH |
| Ground trace of 2 mm to the via | 1.81 nH | 2.60 nH | 2.62 nH |
| Hole of 0.8 mm in the plane below the trace | 1.40 nH | 2.31 nH | 2.47 nH |
| The same hole, 0.5 mm to the side | 1.40 nH | 2.16 nH | 2.21 nH |
| The same hole, 0.8 mm to the side | 1.40 nH | 2.13 nH | 2.18 nH |
| Hole of 0.44 mm below the trace | 1.40 nH | 2.18 nH | 2.25 nH |
| Edge of the plane below the trace | 1.40 nH | 2.34 nH | 2.52 nH |
| Trace 0.4 mm inside the edge | 1.40 nH | 2.15 nH | 2.20 nH |
| Trace 0.4 mm outside the edge | 1.40 nH | 3.21 nH | 4.94 nH |
| No plane, ground trace on the top | 3.47 nH | 4.56 nH | 4.82 nH |
| Plane and ground trace on the top | 1.20 nH | 1.98 nH | 2.17 nH |
| Supply only through a plane | 0.69 nH | 2.06 nH | 2.32 nH |
| Supply through a plane and a trace | 0.37 nH | 1.43 nH | 2.18 nH |

In all 13 layouts the Python result is between the two bounds. On 4800 random boards (traces of 1.5 mm to 40 mm, up to two planes, holes) the upper bound was always at least 1.11 times the lower one.

**Known limits**

- The upper bound uses one way for each net. If two ways carry the current in parallel, it can be about 1.5 times too high, and for two equal traces 2 times.
- Copper of less than 25 mm² on a layer is no mirror. For wide copper above wide copper without such a mirror, the upper bound can be 2 to 3 times too high.
- A capacitor near a large pad, such as the thermal pad of an IC, gets a loop to the middle of this pad. This is longer than the real one.
- For each net, the pads with the smallest straight distance count, and not those with the smallest inductance.
- The prediction of a fix uses the zone fill of now. After the move KiCad must fill the zones again: the clearance hole of the new via then exists, and that of the old via does not. This is not in the prediction.
- One check needs about 4 ms on a board with 500 parts, and the first one 0.3 s to read the copper of the nets. The search for a fix needs 0.1 s to 0.4 s. On a board with 1100 parts and 10 layers it needed 1 s to 4 s.
