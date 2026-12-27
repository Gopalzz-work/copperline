# Impedance of traces

The subject is a net, or a pin or a piece of copper on it. "The trace" is all tracks of this net. The checks are incomplete if the net is not completely routed. A zone or shape on the net of the trace has no width, so it counts as not compared.

| Rule | How it measures | Error | Incomplete, absent or outside the model | Fix |
|---|---|---|---|---|
| Impedance of a trace (`impedance.single`) | Makes one cross-section for each 0.5 mm of the trace, and at least one for each track. The distances between them are not equal, so openings or copper at equal distances cannot be between all of them. It gives the smallest and the largest impedance. | Usually 2 % to 3 %. More where the potential of the copper beside the trace is not known. | Incomplete without a stackup or without a permittivity for each dielectric, or with a text on copper near the trace. Outside the model if no part of the trace has a valid cross-section. | None |
| Differential impedance (`impedance.differential`) | The same for the parts where the two traces of a pair are parallel on one layer. | Usually 3 % to 4 % | The same. Also incomplete if the obligation has only one net of the pair. Not examined without a parallel part. | None |
| Trace width (`impedance.trace_width`) | The smallest and the largest width of all tracks of the net. As in KiCad, a track that is completely in a wider track also counts. | 0 | Not examined without a track | Gives up to eight tracks the width of the others |

**The cross-section.** It comes from the copper of the board, and not only from the stackup:

- The nearest plane layer is the reference. On each side of the trace, the plane must be complete for one height of the trace above it. An edge farther away can still increase the impedance, so the range includes this: about 5 % for one edge at one height, 13 % for two edges at one height, and 0.5 % for two edges at 10 heights. The hole around one via or one pad is no edge if no two points of it are more than 4 mm apart: see "Clearance hole" in [layout measurements](../layout-measurements.md#words). A larger hole is an opening. The definition has no limit for the size, so the check is stricter.
- Copper between the trace and its plane removes the cross-section. This can also be another part of the same trace, on another layer.
- An inner trace also has the layers on its other side, to the next plane. If the plane there has an opening, or if other copper is on a layer before it, the engine calculates both possible impedances.
- Copper of other nets on the layer of the trace counts to five heights, also that of another net of the obligation (but not the other trace of the pair for the differential impedance). It has the ground potential only if a via connects it to the reference plane, not farther from its edge than three heights of the trace, and 3 mm at most. A via in an opening of the plane is not sufficient. For all other copper, such as another trace, the engine calculates with it and without it. The value is the middle, and the error includes both.
- An inner trace between two planes with different materials above and below it has a value only if a via connects the two planes near it: not farther away than three times the distance of the planes. Without this via, the potential of the planes is not known, and the value can be wrong by 20 % or more. This part then has no value.
- The mask on an outer trace has the permittivity in the stackup. If there is none, it is between 3 and 4.

**The calculation** is that of `cp_field_line`: see "Impedance of a trace" in `docs/board-calculations.md`. It is for signals of 200 MHz to 5 GHz. If the cross-section is too large for this band, the calculation uses the part of the band that is valid. The value is the middle of the range with the skin effect and the dispersion, so it is up to 1 % above the static value of other calculators.

**What has no effect.** Copper beside the trace, or an opening of the plane, that is shorter than about 1 mm along the trace does not count: this is 1/30 of a wavelength at 5 GHz. The length continues at the joint of two tracks, in a pad or via, and into a branch. This is only correct for some short parts. If all short parts of a trace together are longer than 1 mm, they all count, also if each of them is short. So a plane with a grid of holes, or a row of short copper beside the trace, is not hidden.

**Openings beneath the middle of the trace.** The engine does not only look at the cross-sections. It calculates the exact length of each opening beneath the middle line of the trace. The clearance holes of other nets count here too, also if each of them is small. The openings of a thermal relief count too, also those of a pad on the net of the plane: a relief is no gap for `return.plane_crossings`, but there is no plane beneath the trace. Only the opening of a via or a pad of the trace itself does not count. If all openings are together longer than 1 mm, each cross-section with a part of them has no plane, and the check is then usually incomplete.

**Parts without a value.** A cross-section can be outside the range of the calculator, for example with a gap of the pair of more than 10 mm, or with other copper less than about 0.02 mm from the trace. Then only this part has no value, and the result is that of the other parts. If more than 1 mm of a net has no valid cross-section, the check is incomplete, and the note gives the length and the reason. If the check is not decided, the note gives the smallest and the largest impedance, each with its place.

**The fix for the width.** Up to eight tracks outside the limit get the width of the first track inside it. With more, there is no fix. A narrower track needs no space, but it must keep its connections: there is no fix if other copper of the net only touches the part that goes away. A wider track needs 0.2 mm to all other copper, holes and vias, also to the other tracks of the fix, and 0.5 mm to the board edge. If no track has a good width, there is no fix, because the trace needs a new route. The prediction is for the end of the range that was outside the limit, and for the smallest width if both were.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Impedance of a trace | The stackup has each dielectric with its permittivity. The parts of the trace without a valid cross-section are together not longer than 1 mm. All copper of the board near the trace is in the cross-section, or its two possible effects are in the range. The openings beneath the middle line, also small ones and those of thermal reliefs, are together not longer than 1 mm, or the cross-sections include them. |
| Differential impedance | The same, and each part of one line that is near the other line has a measured distance: that of the cross-section for parallel parts, and for all other parts a distance that is the same with an error of 2 %. |
| Trace width | All copper of the net is tracks, arcs, vias and pads. A zone or a drawn shape is not compared, so there is no `pass` with one. |

**Copper far away.** For the impedance, unknown copper of each net counts up to ten times the thickness of the board from the rectangle around all copper of the net of the trace. This is the same if the obligation names a pin, a via or a track of the trace.

**Known limits**

- For the impedance, a narrow track that is only partly in a wider track counts with its complete length. An arc in a wider track always counts.
- An arc of the one line beside straight tracks of the other line has no cross-section. The check then measures the real distance there: see "Parts that are not parallel" in [differential pairs](pairs.md). If this is not the distance of the parallel parts, the check is incomplete, and the note gives the place.
- A pair counts where `pair.gap` counts: the parallel part from two pads or vias to the first bend counts only if there is no other one between the same nets. With parts in series, this is a separate decision for each section. The rest of the pair belongs to its uncoupled length.
- The index has no outline for a text on copper. If a text or a drawing without an outline is possibly near the trace on a layer that the cross-section uses, the check is incomplete. A text in the plane has no effect on this, because the fill of the plane goes around it.
- A narrow or wide part of the trace counts at any length, also a short one at a pin.
- A trace has the drawn width on its two faces. The etching makes the upper face narrower.
- A meander counts as separate traces: the effect of one part of the net on the next one is not in the result.
- A board with two layers and a thickness of 1.6 mm usually has an opening less than 1.5 mm from the trace, so most of its traces are outside the model.
- The calculator needs 25 ms to 100 ms for each cross-section. The engine keeps 1024 results, so a second trace with the same cross-section needs no calculation. The first check of a trace usually takes 40 ms to 500 ms, and up to 1.7 s for a net with many widths and gaps (on a computer with a high load).
- A trace with more than 4096 cross-sections (2 m), or with more than 64 combinations of layer and width, is incomplete. A trace of very many short tracks is also incomplete, because it has too many joints. An example is a pair with 3,660 tracks.
- No separate field solver has checked the impedance of a complete board.
