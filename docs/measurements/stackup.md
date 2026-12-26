# Stackup

Both rules need no subject. They read the stackup in the board file, the filled copper and the tracks.

**Signal.** A layer has a trace of a signal if it has a track of a net that is not a supply net and not the ground net of the obligation. A track without a net is no signal.

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Distance to a plane (`stackup.plane_distance`) | For each layer with a trace of a signal: the insulation and the copper layers between it and the nearest other plane layer. The value is the largest of these. The note gives the part of the plane layer that has copper. | 0 with a stackup | Absent if a layer with signals has no other plane layer. Without a stackup, an estimate for a board with more than two layers. Not examined without a signal. | None |
| Asymmetry (`stackup.asymmetry`) | Compares each layer with the one at the same distance from the middle of the board. It counts the layers without an equal one: the same thickness of copper, and both or none is a plane layer. An outer layer with a trace of a signal is no plane layer here. For two layers only the thickness counts. | 0 | Incomplete without a stackup, or if a zone without a fill can be a plane | None |

**A stackup that is not known.** The engine reads the stackup only if it knows each layer in it. Between two copper layers there must be a "core" or a "prepreg", each copper layer must have the type "copper", and each of these layers needs a thickness. Else all rules work as without a stackup, because a wrong distance to a plane can hide a fault.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Distance to a plane | The stackup is known, the board has an edge, and no zone without a fill can be a plane. A text on copper is no plane. |
| Asymmetry | The same |

**Unknown copper far away.** These rules use the copper of their nets on the complete board. So a zone of such a net without a fill, a hatched drawing or a counterbore in this copper also has an effect if it is far from the objects of the obligation. The note says this. A zone without a fill has an effect only if it is large enough to change a plane layer. The same is true for all counterbores together.

**Known limits**

- Distance to a plane: a board with two layers and without a stackup uses the thickness of the board. The error is then 0.1 mm, for copper of 17.5 to 70 µm and solder mask of 0 to 25 µm.
- Asymmetry: two distances are equal if they differ by 1 µm or less, because a stackup has rounded numbers. The distance is only that of the insulation, so a different thickness of copper gives one finding and not more.
- A fix needs another stackup. The engine does not propose one, because it changes the impedance of all traces.
