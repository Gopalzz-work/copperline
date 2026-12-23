# Impedance of traces

The subject is a net, or a pin or a piece of copper on it. "The trace" is all tracks of this net. The checks are incomplete if the net is not completely routed. A zone or shape on the net of the trace has no width, so it counts as not compared.

| Rule | How it measures | Error | Incomplete, absent or outside the model | Fix |
|---|---|---|---|---|
| Impedance of a trace (`impedance.single`) | Makes a cross-section each 0.5 mm of the trace, and at least one for each track. It gives the smallest and the largest impedance. | Usually 2 % to 3 %. More where the potential of the copper beside the trace is not known. | Incomplete without a stackup or without a permittivity for each dielectric. Outside the model if no part of the trace has a valid cross-section. | None |
| Differential impedance (`impedance.differential`) | The same for the parts where the two traces of a pair are parallel on one layer. | Usually 3 % to 4 % | The same. Also incomplete if the obligation has only one net of the pair. Not examined without a parallel part. | None |
| Trace width (`impedance.trace_width`) | The smallest and the largest width of all tracks of the net. | 0 | Not examined without a track | Gives one or two tracks the width of the others |

**The cross-section.** It comes from the copper of the board, and not only from the stackup:

- The nearest plane layer is the reference. On each side of the trace, the plane must be complete for one height of the trace above it. An edge farther away can still increase the impedance, so the range includes this: about 5 % for one edge at one height, 13 % for two edges at one height, and 0.5 % for two edges at 10 heights. The clearance hole of one via or pin is no edge.
- An inner trace also has the layers on its other side, to the next plane. If the plane there has an opening, or if other copper is on a layer before it, the engine calculates both possible impedances.
- Copper of other nets on the layer of the trace counts to five heights, also that of another net of the obligation (but not the other trace of the pair for the differential impedance). It has the ground potential only if a via connects it to the reference plane 3 mm or less away. A via in an opening of the plane is not sufficient. For all other copper, such as another trace, the engine calculates with it and without it. The value is the middle, and the error includes both.
- The mask on an outer trace has the permittivity in the stackup. If there is none, it is between 3 and 4.

**The calculation** is that of `cp_field_line`: see "Impedance of a trace" in `docs/board-calculations.md`. It is for signals of 200 MHz to 5 GHz. If the cross-section is too large for this band, the calculation uses the part of the band that is valid. The value is the middle of the range with the skin effect and the dispersion, so it is up to 1 % above the static value of other calculators.

**What has no effect.** Copper beside the trace, or an opening of the plane, that is shorter than about 1 mm along the trace does not count: this is 1/30 of a wavelength at 5 GHz. If more than 1 mm of a net has no valid cross-section, the check is incomplete, and the note gives the length and the reason.

**The fix for the width.** One or two tracks outside the limit get the width of the first track inside it. A track can always be narrower. A wider one needs 0.2 mm to all other copper, holes and vias, and 0.5 mm to the board edge. If no track has a good width, there is no fix, because the trace needs a new route. The prediction is for the end of the range that was outside the limit, and for the smallest width if both were.

**Known limits**

- A pair counts where PAIR_GAP counts: the parallel part from two pads or vias to the first bend counts only if there is no other one. The rest of the pair belongs to its uncoupled length.
- A narrow or wide part of the trace counts at any length, also a short one at a pin.
- A trace has the drawn width on its two faces. The etching makes the upper face narrower.
- A meander counts as separate traces: the effect of one part of the net on the next one is not in the result.
- A board with two layers and a thickness of 1.6 mm usually has an opening less than 1.5 mm from the trace, so most of its traces are outside the model.
- The calculator needs 25 ms to 100 ms for each cross-section. The engine keeps 1024 results, so a second trace with the same cross-section needs no calculation. The first check of a trace usually takes 40 ms to 500 ms, and up to 1.7 s for a net with many widths and gaps (on a computer with a high load).
- A trace with more than 4096 cross-sections (2 m), or with more than 64 combinations of layer and width, is incomplete.
