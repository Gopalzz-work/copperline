# Fabrication check

## Added

- Added `copperline check package`. It reads the Gerber X2, drill, netlist, placement and BOM files of a board again and compares them with each other, with the board and with the limits of the fabricator. It also compares the shape of each pad and of its openings in the mask and the paste, the nets, and the parts that are not fitted. It finds a missing, old, exchanged or changed file by name. It accepts only the forms of a file that KiCad 10 writes: see [Accepted forms](../fabrication-check.md#accepted-forms). Pads of one pin without a connection, such as a thermal pad and its vias, can touch each other. [Issue #71](https://github.com/Gopalzz-work/copperline/issues/71).
- Added the profile `profiles/fab-jlcpcb.json` for JLCPCB FR-4 boards, and custom profiles for other fabricators. A limit without a value is NOT CHECKED. No value comes from another profile.
- Added rotation records with a review by a person, and `copperline export placement`, which corrects only the parts with a reviewed record.
- Added `copperline check same-package`, `check fab-profile` and `check rotations`.
- Added the fuzz modes `fab-gerber`, `fab-drill`, `fab-netlist`, `fab-table` and `fab-profile`.

## Not included

The export of the package with its record, and the proof of the ERC, DRC, unrouted connections and schematic parity, are later parts of the issue. Until then, `check package` always has one open check, `kicad_proof`, and ends with exit code 3.

## Documents

| Question | Read |
| --- | --- |
| How do I check the files for the fabricator? | [Fabrication check](../fabrication-check.md#commands) |
| How do I use another fabricator? | [Custom profile](../fabrication-check.md#write-a-custom-profile) |
| How do I correct a rotation? | [Rotation records](../fabrication-check.md#rotation-records) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/fab.md) |

## Manual C review

Reviewed files: `gerber_*.c`, `drill_read.c` and `fab_*.c`. The review used the Power of Ten rules and the CERT C and MISRA C guidance of the project. It is a review by an agent and does not establish compliance.

### One object of 255 MiB in the shared storage

- **Rule:** no dynamic memory (Power of Ten rule 3).
- **Decision:** `CpFabWork` is a member of the shared storage in `command_storage.h`. A demo board of KiCad has 26,000 copper objects, and the limits permit 524,288 objects with 4,194,304 points.
- **Risk:** a program with too much static memory cannot start on Windows. All commands share this storage, so the program does not become larger by this object. The system gives real memory only to the parts that a command uses.

### One rule for each shape

- **Reason:** separate rules for boxes, edges and corners gave false failures for correct packages with free, turned or moved pads.
- **Decision:** `cp_fab_fit` compares each image with one rule and one tolerance. One function for each pad shape gives only its body. Points on the edges only find a difference: a pass needs equal parameters or the exact comparison below. The origin of the netlist needs a hole or the board before it can support a failure.
- **Evidence:** the real KiCad 10.0.9 exported 2,394 random packages with all pad shapes, also with equal pad numbers, with pads of one pin that cover each other, and with free pads of several parts. The check with and without the board gave no false failure.
- **Risk:** a difference of less than 0.006 mm is not found. A new KiCad version can draw other lines. `installed_fab_random_kicad` finds this.

### Only the forms of KiCad

- **Reason:** the second review changed files by hand and got a wrong pass from an area in the outline, a window between overlapping pieces, an aperture in an area and a calculation in a macro. More test points would find only these examples.
- **Decision:** the readers have a list of the commands and of the place of each one, and refuse all other files. The text of a macro must be the one of KiCad 10.0.9, so there is no expression. The outline is only lines and arcs, with their width. The code that read other forms is removed.
- **Evidence:** `test_places` and `test_drill_places` try each command at each place. `installed_fab_forms` has the examples of the review. In `installed_fab_mutations`, a program with its own reader and its own raster image makes random changes in correct packages. After the second review, the previous code passed 600 of 8,000 changes: new flashes, lines and widths, overlapping pieces, apertures in an area and changed attributes. The third review found faults that these changes could not show. So the program now also deletes and moves objects, changes arcs and holes, and cuts thin slits, and it compares the connected pieces and the holes. There were two runs with 18,000 changes. In the first run, 11,785 files differed from the board, and in the second run, with the last code, 11,750. The numbers are different because the second run had more boards to choose from, so the same start values changed other files. In each run, one of these files passed `copper`: a removed ring of a via on a layer where the board removes unused copper, which is a limit in the guide. The previous code passed 9 in the first run. It was not in the second run.
- **Risk:** a new KiCad version can write another form. Then the check refuses a correct file and never passes a wrong one. `installed_fab_random_kicad` finds this.

### The exact comparison of two shapes

- **Reason:** a pass from tested points can miss a window between them.
- **Decision:** `fab_sweep.c` moves a line over the edges of all pieces and stops at each end and each crossing. Between two stops, the edges have one order, so each place is tested. The direction of the line is not the direction of an edge. If it is, the check uses another direction. Each table has a fixed size, and the steps count in the limit of all searches. A first movement finds the edge of the shape of the board. The comparison then uses only this edge, because the pieces of a free pad can have thousands of edges.
- **Risk:** the positions are `double` values, and gaps of up to 3 nm count as rounding. A circle has at most 0.00025 mm difference from its straight lines. When a table is full, or when a contour covers a place two times, the result is NOT CHECKED.
- **Evidence:** `unit_fab_sweep` compares 400 random windows and notches with their depth from plain arithmetic, a slit of 0.00001 mm in 90 directions, and each limit. The 12 largest demo boards of KiCad give the same results as before, and the largest one uses 54 percent of the steps in place of 66 percent.

### The connected pieces and the holes of a shape

- **Reason:** the third review removed a strip of 0.005 mm at the seam of two lines, and the check passed. Each place of a strip that is narrower than two times the tolerance is near an edge, so a rule with only a distance cannot find it.
- **Decision:** `fab_pieces.c` finds the connected pieces and the holes of both shapes while the line of `fab_sweep.c` moves. Each piece and each hole must have one partner. This is a rule for all pads and openings of the copper, the mask and the paste, and the shape is not made smaller or larger for it. A difference gives NOT CHECKED, because the rounding of KiCad can also open or close a seam.
- **Evidence:** `installed_fab_limits` has the two exports of the review. `installed_fab_limits_kicad` makes boards whose shapes overlap by -0.02 mm to 0.02 mm, and a second board of each one with one other overlap. The real KiCad exports both. The previous code passed the package of the first board for the second board, and this code does not. `copperline-fab-mutate` compares the pieces and holes of all files with its own code.
- **Risk:** more packages are NOT CHECKED. In 2,394 random packages, this is the copper of 85 and the openings of 141. A piece or a hole of up to 0.006 mm needs no partner, and a gap of up to 0.000003 mm counts as no gap.

### The arcs of KiCad

- **Reason:** KiCad changes some arcs to straight lines when it reads the board. The check had a limit of 0.05 mm for tracks, and none for the outline and the pads, so correct packages failed.
- **Decision:** `fab_arc.c` has the calculation of KiCad 10.0.9: `CalcArcCenter` and `IsStraightArc` in `trigo.cpp`, `SetArcOrSegment` in `eda_shape.cpp`, `IsDegenerated` in `pcb_track.cpp` and `PLOTTER::Arc` in `GERBER_plotter.cpp`. After the check reads the board, it changes exactly these arcs to lines. All checks then use the lines. An arc whose middle KiCad cannot write gives NOT CHECKED.
- **Evidence:** the real KiCad exported 360 random boards with arcs of large radii at different places. No correct package failed, and no package of the board with another radius passed.
- **Risk:** the calculation needs `double` values with the same rounding as KiCad. An arc that is exactly at the limit can have another result on another processor. It then fails and does not pass.

### The outline in its full length

- **Reason:** the check compared circles and arcs only at some points, so four short parts passed in the place of a round cutout.
- **Decision:** `fab_board_outline.c` divides the outline of the board into straight sides, at most 0.00025 mm away from it. Each side of the board must be covered from its start to its end by the file, and each side of the file by the board. The number of sides and the work have fixed limits.

### Values of the board

- **Reason:** the reader ignored a margin of more than 1 m and used the value of the footprint or the board. A paste margin of -1518.49 mm in a demonstration board of KiCad gave a false `opening_missing`.
- **Decision:** `fab_field.c` gives three results: no value, a value, and a value that is not known. It uses the conversion of the board reader, which is the one of KiCad. A value that is not known, or an opening of more than 1 m, gives NOT CHECKED. The same rule applies to the ratio of the paste, the least width of the mask, the thickness, and the number of layers in the job file.

### Pads of one pin

- **Reason:** a correct demo board of KiCad failed, because KiCad gives each pad of a pin without a connection a net of its own.
- **Decision:** two such nets are one pin only when the part and the number are the same, both names are generated by KiCad, and no pad of another pin has these nets. All other contacts of two nets are short circuits. A name that the netlist cuts gives NOT CHECKED. Without the board, or when two parts of the board have one reference, a contact gives NOT CHECKED.
- **Evidence:** `installed_fab_pins_kicad` compares nine variants of one board with the DRC of KiCad 10.0.9. They agree except in two cases. KiCad does not report a generated name that another pin uses too: the check gives a failure. KiCad reports a pad with a net and a pad of the same pin without one in only one order of the pads: the check accepts both, because there is no second net.
- **Risk:** a new KiCad version can generate other names. Then the check gives a false failure and not a false pass.

### The edge of a free pad with several shapes

- **Reason:** the distance to the nearest edge of one shape is too small at a seam between two shapes. A missing strip of an opening passed there.
- **Decision:** `depth_of` divides the circle around a point into cells until each cell is in one shape or is smaller than 0.003 mm. The number of cells is fixed. When there is no place for a cell, or when two shapes are nearer than the rounding of KiCad, the result is NOT CHECKED.
- **Evidence:** `test_seams` compares 400 random pads of 2 to 6 rectangles with openings from plain arithmetic. The old code accepted more than 110 of 400 openings with a missing strip. A longer run with 40,000 pads found no difference.

### Parts and arcs of a free pad

- **Reason:** the fourth review of the pull request found two false failures. One flash of a pad with two parts can be so near to the full shape that it alone gives no result. The check then did not look at the two flashes together, and the second one was `copper_extra`. An arc whose mid point is not in its middle gave `pad_differs`, because KiCad draws another arc.
- **Decision:** `compare_pad` looks at all flashes or areas of the pad together before it reports one of them as extra copper. When one of them alone gives no result, only copper of the same net can be a part. `center_arc` in `fab_arc.c` puts the mid point in the middle of the arc that KiCad 10.0.9 draws. It does the calculation of `EDA_SHAPE::SetArcGeometry` and `ARC_CHORD_PARAMS`. The comparison of the shapes and its tolerance are the same as before.
- **Evidence:** `installed_fab_pieces` has a real export with these pads, also as areas, and wrong boards for each of them. In 1,200 random pads with shapes that are apart, the previous code failed 230 correct packages and this code none. In 800 random pads with arcs, the previous code failed 281 and this code 1, which is the limit for large arcs in the guide. A second board for each pad, with one other width or place, did not pass, except when the change is hidden in another shape and the files are equal.
- **Risk:** a new KiCad version can draw such an arc in another way. Then the check gives a false failure and not a false pass. `installed_fab_limits_kicad` finds this.

### Other findings

| Subject | Review result |
| --- | --- |
| Recursion and loops | No recursion. Many objects at one place can need the square of their number, so all searches of one check share a limit of 1,000,000,000 steps. Each measurement of a shape or of two edges counts its own steps, and a search stops when the limit is reached. The searches for names and apertures in the files have a second limit of the same size. When there is no place for a name, all checks that use names give `limit_reached`. The text of the macros has a limit of 512 MiB, because each aperture reads its macro again. The outline comparison has its own limit. After a limit, the checks give `limit_reached` and never a pass. |
| Assertions | The code has no assertions (Power of Ten rule 5). Each function returns an error for wrong input instead, and the tests give these errors. |
| Integer safety | Coordinates are at most 1 m, and the middle of an arc is at most 1 km away. All differences and products use 64 bits or `double`. A number with too many digits is refused. |
| Floating point | Distances use `double`. A value fails only when it is more than 0.001 mm out of a limit, which is much more than the rounding error. |
| Pointers and strings | Readers use offsets into one buffer with a known length. The readers of the Gerber, drill, netlist, CSV and profile files were fuzzed. The last run had 1,200,000 inputs. Before it, the fuzzer found a read behind the text of a macro, which is corrected and has a test. The comparison of a package ran with 21,000 packages with random damage and the same sanitizers. A second search made one small change at a time in the first four fixture packages, 27,000 in all, and an agent looked at the changes that gave the same report. All truncated lengths of the fixtures ran with the address and undefined behaviour sanitizers. |
| Files | The check only reads. `export placement` creates a new file through the existing directory-handle functions and never replaces one. |
| Untrusted input | A package can come from another person. Each fixed limit gives a failure or NOT CHECKED, never a pass. |

### Analyzer exceptions

| Exception | Reason |
| --- | --- |
| `bugprone-easily-swappable-parameters` at functions with two neighbouring numbers, such as a layer and an object | The names and the callers show the order. A structure for two numbers makes the code longer and does not help the reader. |
