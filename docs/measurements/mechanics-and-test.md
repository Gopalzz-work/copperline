# Mechanics and test

| Rule | How it measures | Error | Incomplete, absent or none found | Fix |
|---|---|---|---|---|
| Position of a locked part (`mechanics.lock_offset`) | The straight distance between the given position and the position on the board: of a part, of the pad of a pin, or of a via. The note says if the part is not locked in KiCad. | 0 or 1 nm | Incomplete without a given position, or with more than one subject | Moves the part back. Not if it is locked in KiCad, or if the place is not free. |
| Height (`mechanics.height`) | The height of the highest part in a rule area. A part that is not fitted has no height and does not count. A part is in the area if a part of its courtyard is. Without a courtyard, its pads and its drawing count. The area is for the sides of the board that its layers name. It is 0 without a part. | 0 | A part without a known height is not compared, and the check is then incomplete, but a known part that is too high still fails. Incomplete if the area has no outer layer. | Moves the highest part out of the area, to the nearest free place. The value is then that of the second highest part. |
| Overlapping courtyards (`mechanics.courtyard_overlaps`) | Counts the pairs of parts with courtyards that overlap on the same side of the board. As in KiCad, an overlap of less than 10 µm does not count. Arcs and circles have the points that KiCad gives them, so there this distance is from 5 µm to 15 µm. Without a courtyard, the pads and all drawings of the part count. A part that is not fitted does not count. With subjects, each pair must have a subject. | 0 | A part with an open courtyard, or with neither a courtyard nor drawings, is not compared. The note names the parts. | Moves the part with fewer pads to the nearest place that is free and has no overlap |
| Mark for the polarity (`mechanics.polarity`) | Counts the subjects without a mark on the silk screen. | 0 | A part with only a drawing or a text of the board near it (2 mm) is not compared: a person must look if this is the mark. | None |
| Access for test needles (`mechanics.test_access`) | Counts the nodes without a target. A target is a pad or a via without solder mask on one side, and not beneath a part there. A part without a courtyard covers its pads and its drawing, but only on its own side: the pins of a header are targets on the other side. | 0 | Incomplete if a courtyard is open | None. A new test point needs a place that a person selects. |

**Height of a part.** KiCad has no field for the height, and the size of a 3D model is not in the board file. The check reads each property of the part with the word "height" in its name, such as "Height" or "MAXIMUM_PACKAGE_HEIGHT". Only these texts are a known height:

| Text | Examples |
|---|---|
| A number with or without a unit. "max", "max." or "maximum" can be before or behind it. | "1.2", "1.2 mm", "47 mil", "max 900 um", "1.2 mm (max)" |
| The same, and a second one in parentheses | "0.047 in (1.20 mm)" |
| The same, a line with spaces, and a second one | "0.5 - 1.5 mm", "0.5 mm - 1.5 mm" |

The units are mm, mil, mils, in, inch, inches, um and the sign for an inch ("). Without a unit, the number is in millimetres. If only the second part of a range has a unit, both have it. The larger part counts. Each other text is not a known height, also a list, a decimal comma, a tolerance such as "1.2 mm +/- 0.3 mm", or "typ". Give the part a field "Height", for example "1.2 mm".

**When a part has a mark.** The check turns the pads of the part by 90, 180 and 270 degrees. If the pads then come to pads again, the part fits in more than one direction, and something must show the correct one:

- a line of the part on the silk screen of its side that is not at the same place after this rotation (more than 0.15 mm away), or
- a text of the part on the silk screen, such as "+", "K" or "1", but not its reference or its value, or
- one square pad between round ones.

A part that fits in only one direction needs no mark.

**Nodes and targets.** Without a subject, each net with two or more pads is a node. A subject can be a net, a pin or a part with all its nets. The note gives the nodes that only one side reaches, and the size of the smallest target. The pad of a part is beneath this part, so it is no target. Only two kinds of parts have no body, and their pads are targets: a test point, with a reference such as TP1, and an edge connector, which has only pads of the KiCad type "Edge connector". A part without pads and with only drawings or texts on the silk screen, such as a frame or a logo, has no body too. If this part has a 3D model or a property for its height, such as a display, it has a body. If nothing of it is drawn, its place is not known, and the check is incomplete. A part that is not fitted has no body, but its pads are targets, because nothing covers them. Each other part has a body, also if it is not in the list of parts, such as a shield. A named pin without a net is not compared, and the check is then incomplete. The solder mask on a via comes from the via, or else from the settings of the board. If both say nothing, the via has solder mask.

**Proven values.** See [the conditions for all rules](../layout-measurements.md#proven-values). In addition:

| Rule | The value is proven if |
|---|---|
| Position of a locked part | The obligation gives one position for one part, pad or via. Copper has no effect. |
| Height | Each part in the area has a known height: see the table above. The courtyards in the area are closed, or the pads and drawings of the part give its place. |
| Overlapping courtyards | Each compared part has a closed courtyard, or drawings or pads. |
| Mark for the polarity | For each subject, the marks above decide. If only a drawing of the board near the part can be the mark, there is no value. |
| Access for test needles | Each courtyard is closed. The solder mask of each via comes from the via or from the settings of the board. |

**Known limits**

- Locked position: the check does not measure the angle and the side of the board.
- Height: a part on the other side of the board with pins that come out in the area counts as a part without a known height if it has no courtyard. If it has one, only the courtyard counts, and the pins have no effect.
- Height: a part without pads and drawings has no place, so it counts as a part without a known height in each area.
- Height and courtyards: a drawing of a part around the complete board, such as the frame of a drawing sheet, is no body. Only its line counts, and not the area in it.
- Courtyards: if the ends of two lines have a gap of up to 20 µm, the outline has the same points as in KiCad. One of the two ends then goes away, and the order of the lines in the file decides which one. The points of a Bézier curve can be some µm away from those of KiCad.
- Courtyards: a pair that overlaps on both sides of the board counts one time. KiCad does not compare parts without a courtyard, but this check does.
- Polarity: the check does not know if the mark is at the correct pin, and if the part hides it. A person must compare it with the data sheet.
- Polarity: only rotations by quarter turns count.
- Test access: the check does not measure the distance between the targets. The smallest target is only in the note.
- The fixes do not move connectors, holes, switches, crystals and locked parts.
- A fix moves only the part. Its traces stay where they are, so route them again.
