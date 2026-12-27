# Check of fabrication files

Copperline checks the files that go to a board fabricator before you order the board. It reads the files again and compares them with each other, with the board and with the limits of the fabricator. It does not need a KiCad installation, and it never changes the package or the board.

| Question | Section |
| --- | --- |
| How do I run the check? | [Commands](#commands) |
| Which files does a package need? | [Files of a package](#files-of-a-package) |
| What does each check compare? | [Checks](#checks) |
| How do I use another fabricator? | [Fabrication profiles](#fabrication-profiles) |
| How do I correct the rotation of a part? | [Rotation records](#rotation-records) |
| How do I plan the tests of the first board? | [Test access](#test-access) |
| What does a code mean, and what is the next step? | [Codes](#codes) |
| What does the check not find? | [Limits of the check](#limits-of-the-check) |

Copperline does not make the package yet. [Export the files with KiCad](#export-the-files). The command that exports a package is a later part of [issue #71](https://github.com/Gopalzz-work/copperline/issues/71). Until then, the check `kicad_proof` is always NOT CHECKED. Use `check board` to prove the board with KiCad: see [Board proof](board-proof.md).

## Commands

```text
copperline check package <directory> --profile <profile.json>
    [--board <board.kicad_pcb>] [--rotations <records.json>] [--access <plan.json>]
copperline check same-package <directory> <directory>
copperline check fab-profile <profile.json>
copperline check rotations <records.json>
copperline export placement <placement.csv> --rotations <records.json> --output <new.csv>
```

Each command writes one JSON document. All lengths in a report are millimetres.

| Exit code | Meaning |
| --- | --- |
| `0` | All checks passed. |
| `2` | An input cannot be used. The document names the item and the reason. |
| `3` | A check failed, or a check is NOT CHECKED. `check package` always ends with `3` until `kicad_proof` exists, so read `ok` and `not_checked`. |
| `4` | The board has an item that Copperline does not know. The document names it. |

`check package` has the result `ok` when no check failed, and `complete` when no check is open. A package is ready only when both are `true`. `failures` comes first, then `not_checked` with a reason and the next step for each item. `checks` has the state of each check, the number of its objects and the lowest value that it found. A check that looked at no object is never a pass.

Give `--board` always when you have the board. Without it, Copperline compares the files only with each other.

`check same-package` compares two exports of the same board. It ignores only the lines with a date and the record of the package. All other bytes must be equal. A picture is an exception, because KiCad draws each picture a little differently: `not_compared` lists the pictures with other bytes, and the exit code stays `0`. Look at these pictures yourself.

## Export the files

These commands of KiCad 10 make the files that the check reads. Use an empty directory.

```sh
kicad-cli pcb export gerbers -l F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts -o out/ board.kicad_pcb
kicad-cli pcb export drill --excellon-separate-th -o out/ board.kicad_pcb
kicad-cli pcb export pos --format csv --units mm --exclude-dnp -o out/board-pos.csv board.kicad_pcb
kicad-cli pcb export ipcd356 -o out/board.d356 board.kicad_pcb
kicad-cli pcb export step -o out/board.step board.kicad_pcb
kicad-cli pcb export pdf --mode-single -l F.Fab,F.Courtyard,Edge.Cuts -o out/board-assembly.pdf board.kicad_pcb
kicad-cli pcb render --side top -o out/board-top.png board.kicad_pcb
kicad-cli sch export bom --exclude-dnp --fields "Reference,Value,Footprint,QUANTITY,DNP,LCSC" --labels "Refs,Value,Footprint,Qty,DNP,LCSC" -o out/board-bom.csv board.kicad_sch
```

To use the drill origin of the board, add `--use-drill-file-origin` to the Gerber and position exports and `--drill-origin plot` to the drill export. Use one origin for all files. Do not use the option `--no-netlist`: without the names of the nets, `copper` is NOT CHECKED, and also `connections` when the board has a net tie or when the netlist cuts a name. With `--disable-aperture-macros`, KiCad draws some pads as areas. The check compares them too, but `connections` can be NOT CHECKED when a pad has an offset. KiCad 10.0.9 does not write the used origin correctly in the Gerber files, so Copperline finds it: it uses the origin that agrees with the most copper of the board. The report gives it as `gerber_origin`. When the board has a drill origin but no copper, nothing shows which origin the files have, and `outline`, `drill` and `placement` are NOT CHECKED.

## Files of a package

Copperline finds the function of a file from its type and its content. The first part of the name is not used.

| File | Found by |
| --- | --- |
| Copper, mask, paste, silkscreen and outline | `.g*`, for example `.gtl` or `.gbr`, with the Gerber X2 attribute `TF.FileFunction` |
| Drill files | `.drl` in the Excellon format, with one file for the holes with plating and one for the holes without it. The coordinates must have a decimal point. See [Accepted forms](#accepted-forms). |
| Gerber job file | `.gbrjob` |
| Netlist | IPC-D-356, `.d356` or `.ipc` |
| Placement | CSV with the columns for the reference, position, rotation and side |
| BOM | CSV with the columns for the reference, value and footprint |
| 3D model, assembly drawing and picture | `.step`, `.stp`, `.pdf`, `.png`, `.jpg`, `.jpeg` or `.svg` |
| Record of the package | `copperline-package.json` |

A missing file, a second file with the same function and an unknown file are failures, also when the record lists the file. Only an assembly drawing and a picture can be there two times, for example for the top and the bottom. Without a record that lists the second one, it is NOT CHECKED with the code `duplicate_file`, because it can be an old file. A drill file in the Gerber format is an unknown file: export the drill files in the Excellon format. KiCad can also write drawings that a fabricator does not make, for example `AssemblyDrawing` and `Drillmap`. The package can have them. When there is no record and the job file does not list such a drawing, `layers` is NOT CHECKED with the code `job_mismatch`, because the drawing can be an old file. KiCad does not list its drill maps, courtyards and margins. A Gerber file with any other function, or without one, is an unknown file. A paste file is necessary when the board has pads with paste on that side. The record has the schema `copperline.fab-package.v1`: the SHA-256 of the board and of each file, the versions of KiCad and Copperline, and the exceptions. An exception names a check, a reason and its evidence. It changes no result. The record is checked only with `--board`.

### Accepted forms

The check knows the forms that KiCad 10 writes, and it accepts only these. The reader refuses a Gerber or drill file with another command, or with a command at another place, and gives `unreadable_file` with the line. An item with another shape gives a failure or NOT CHECKED. It never passes. So a package of another program, or a file that a person changed, can be correct and not pass.

| File | Accepted forms, in this order |
| --- | --- |
| Gerber header | `%TF` attributes and `G04` comments, `%FSLAX45Y45*%` or `%FSLAX46Y46*%`, `%MOMM*%`, `%LPD*%`, `G01*` |
| Gerber macros | `%AM` with the name and the exact text of KiCad: `RoundRect`, `RotRect`, `HorizOval`, `Outline4P` to `Outline8P`, and `FreePoly` with a number. `FreePoly` is one closed outline of plain numbers. There is no calculation, and no macro has another shape. |
| Gerber apertures | `%ADD` with `C`, `R` or `O` without a hole, or with one of the macros of the file, and its `%TA.AperFunction` |
| Gerber image | `Dnn`, `D01`, `D02` and `D03` with X and Y, `G01`, `G02`, `G03`, `G75`, `%LPD*%`, `%LPC*%`, `%TO.P`, `%TO.N`, `%TO.C`, `%TD`, `%TA.AperFunction` and `G04`. A line starts after `D02`. |
| Gerber area | `G36`, one contour that starts with `D02` and is closed, `G37`. Only `G01`, `G02`, `G03`, `G75` and `D01` can be between them. |
| Outline | Only lines and arcs, with the width of the line on the board. An area or a flash gives NOT CHECKED with `outline_form`. |
| Drill header | `M48`, comments with the attributes of the file, `FMAT,2`, `METRIC` or `INCH`, and for each tool its `TA.AperFunction` and `TnnC`, then `%` |
| Drill holes | `G90`, `G05`, `Tnn`, X and Y, a slot with `G85` or as a route with `G00`, `M15`, `G01`, `M16` and `G05`, then `M30` |

The evidence is the source code of KiCad 10.0.9: `GERBER_plotter.cpp`, `gbr_plotter_aperture_macros.h`, `gbr_metadata.cpp` and `pcbplot.cpp` for the Gerber files, `plot_brditems_plotter.cpp` and `plot_board_layers.cpp` for the shapes of each layer, and `gendrill_excellon_writer.cpp` for the drill files. In Copperline, `gerber_form.c` has the list of the Gerber commands, `gerber_macro.c` the text of the macros, and `drill_read.c` the list of the drill commands. A test compares each command at each place with these lists.

## Checks

| Check | Comparison |
| --- | --- |
| `files` | All necessary files are there one time and can be read. |
| `record` | The files and the board have the SHA-256 values of the record. |
| `layers` | The copper layers are complete. The job file has the same files, number of layers and thickness as the package and the board. When one of these values is not there, `layers` is NOT CHECKED with `missing_input` and the name of the value. Each drill file goes from the first to the last layer, or it has the blind or buried vias between two layers. |
| `export` | The attributes of all files name one project, revision and origin. A line of the legend is at its place. |
| `drill` | The holes of the drill files, the netlist and the board are equal in both directions, also in their layers. With the board, a hole of a via and a hole of a part must have the correct function in the drill file, because their limits are different. When the drill files have no plated hole but the netlist has some, `connections` is NOT CHECKED. |
| `connections` | The copper of the Gerber files and the holes connect the pads of each net, and no two nets. |
| `copper` | Each track, via, pad and filled zone of the board is in the Gerber files, with the same shape and net, and the files have no other copper. This finds a changed fill or teardrop. See [Shapes](#shapes). |
| `outline` | The board and the outline file have the same lines and arcs with the same width. Each line, circle and arc is compared in its full length, in both directions. |
| `openings` | Each pad with mask or paste, and each via that the mask does not cover, has its opening in the mask and paste files, with the shape of the pad and the margins of the pad, the footprint or the board. The files have no other opening. See [Shapes](#shapes). |
| `placement` | Each part has the position, side, rotation, value and footprint of the board. A part that is not fitted is not in the file. |
| `rotation` | Pin 1 of the part and of the model of the assembler are at the same place. |
| `bom` | The BOM, the placement and the board have the same parts, values and footprints, and the necessary fields have a value. The quantity of a row is the number of its references. A part that is not fitted is not in the BOM. |
| `test_access` | A probe can touch each net of the plan. |
| `kicad_proof` | Always NOT CHECKED until Copperline can export the package. |

The other checks have the name of a [limit](#limits). A measured distance can be 0.001 mm too small, because a drill file has steps of 0.001 mm. So a value fails only when it is more than 0.001 mm out of the limit.

### Shapes

There is one rule for each pad, via and opening, also when it is turned or has an offset: **the image in the file must contain the shape of the board made smaller by the tolerance, and it must be inside the shape made larger by it.** The tolerance is 0.006 mm, because KiCad draws the round parts of a free shape as straight lines that are up to 0.005 mm away. A smaller difference is not found. The image can be a flash, an area, or more than one of them.

A pass has only two reasons. The image has the same form and the same numbers as the shape of the board, or the check calculated the complete difference of the two shapes. For this, a line moves over all edges of all pieces and stops at each end and each crossing, so no place is between the tested ones. A window between pieces that overlap, a slit or a notch is found when a place in it is farther than the tolerance from the edge of the shape. A contour that covers a place two times gives NOT CHECKED.

A strip that is narrower than two times the tolerance is near an edge at each of its places, so the distance alone does not find it. For this reason, the comparison has a second part. **The image must have the same connected pieces and the same holes as the exact shape of the board.** Each piece and each hole must have one partner in the other shape. So a strip that is missing at a seam, a thin slit through a pad and a thin connection between two pieces are found, also when they are much thinner than the tolerance. A difference gives NOT CHECKED with `copper_shape` or `opening_size`, or a failure when the distance is also too large. Two exceptions come from the rounding of KiCad: a gap of up to 0.000003 mm is no gap, and a piece or a hole that is not longer than 0.006 mm in any direction needs no partner.

| Shape | Tolerance |
| --- | --- |
| Circle, oval, rectangle, round or cut corners, trapezoid, and a custom pad without a curve | 0.006 mm |
| Custom pad with a Bézier curve, and the opening of a custom pad with a margin | 0.012 mm, because KiCad makes straight lines two times |

When a custom pad with a curve has an image that is between 0.012 mm and 0.024 mm away, the check cannot decide it. It gives NOT CHECKED with `copper_shape` or `opening_size` and the name of the pad. When the curve turns by more than 60 degrees at one point, the end of this range is 0.048 mm, because KiCad cuts off more there.

The shapes of a custom pad can touch, overlap or be apart. KiCad writes one flash or one area for each part that is apart, and the check compares all of them together. It compares the image with the edge of all shapes together, so a strip that is missing between two shapes is found. When two round shapes only just overlap, KiCad can leave a slit between them, or close one. When their edges cross at a small angle, KiCad can move the corner by more than the tolerance. The check accepts such a corner up to 0.024 mm away when the pieces and holes are the same. In all other cases the result is NOT CHECKED. In 2,394 random boards with very many of these pads, the rule for the pieces and holes gives NOT CHECKED for the copper in 85 boards and for the openings in 141. As in KiCad, a negative mask margin of a custom pad is at most half of the smaller side of its anchor. This does not apply to the paste.

The position of a pad in the netlist can be outside of its copper. So a row of the netlist belongs to the copper with the same part and pin. The board gives the correct offset. Without `--board`, a position outside of the copper gives NOT CHECKED. It also gives NOT CHECKED when pads of one part have the same number and different offsets.

### Pads of one pin

A footprint can have more than one pad with the same number, for example a thermal pad with its vias, or a mounting hole with a ring of vias. When the pin has no connection, KiCad gives each of these pads a net of its own with a name such as `unconnected-(U1-DRAIN-Pad57)_1`. The checks `connections`, `clearance` and `hole_clearance` have one rule for a contact of two pads with the same part and number:

| Nets of the two pads | Result of the contact |
| --- | --- |
| The same net, or one pad has no net | Correct |
| Two generated names `unconnected-(…)`, and no pad of another pin has one of these nets | Correct |
| Two other nets | `short_circuit` |
| A net and a generated name | `short_circuit` |
| A generated name that a pad of another pin has too | `short_circuit`. The DRC of KiCad 10.0.9 does not report this case, because it looks only at the name. |
| The files have no names, and the netlist cuts the name of the part, the pin or the net | NOT CHECKED with `missing_input` |
| There is no `--board`, or two parts of the board have the same reference | NOT CHECKED with `missing_input`, because the two pads can be on two parts |

The netlist cuts a part to 6 characters, a pin to 4 and a net to its last 58. A shorter name is complete.

## Fabrication profiles

A profile has the limits of one process of one fabricator. `profiles/fab-jlcpcb.json` is the profile for JLCPCB FR-4 boards. Its values come from the capability page of JLCPCB, read on 23 December 2026. Read the page again before an order, because a fabricator can change it.

### Write a custom profile

1. Copy `profiles/fab-jlcpcb.json` to a new file outside the package.
2. Change `process`, `revision` and `sources`. Each source has an `id`, a `document` and the date `read`.
3. Write one entry in `boards` for each group of layers and outer copper that has its own limits.
4. Write each limit with `unit` `mm`, its `source` and the `evidence`: the words or the place in the document.
5. Leave out a limit that the fabricator does not state. Never copy the value from another profile.
6. Run `check fab-profile`. For each kind of board, `missing_limits` lists the limits without a value.

Copperline uses only the profile that you give. A limit without a value is NOT CHECKED for that field, and the other fields stay checked. A profile without an entry for the layers and copper of the board judges no limit.

The JLCPCB profile is for boards with 2, 4 and 6 to 32 layers, and with 1 oz or 2 oz of outer copper. The page has no values for 3 and 5 layers. Copperline does not check boards with one layer, or the 2-layer boards with thicker copper. The page has no tolerance for holes without plating, so `npth_hole_tolerance` is NOT CHECKED for a board that has them.

The two legend limits of this profile are only advice, because a thin or near legend line does not change the circuit. To make them failures, change `recommended` to `min` in the rows `silk_line_width` and `silk_clearance` of your profile. The maintainer decided in December 2026 that they stay advice.

A limit can have these members:

| Member | Meaning |
| --- | --- |
| `min`, `max` | The board fails outside of these values. |
| `recommended` | A lower value is counted in `below_recommended` of the report and is not a failure. |
| `values` | The only values that the fabricator offers. A measured value can be 0.01 mm away from one of them. |
| `plus`, `minus` | The tolerance of a hole diameter. |
| `boards` | The kinds of boards for this limit. Without it, the limit is for all of them. |
| `thinner_than` | The limit is only for boards that are thinner than this value. It then replaces the limit without this member. When the thickness of the board is not known, both are NOT CHECKED. |

A distance between two objects and the ring of a hole can only have `min` and `recommended`. A profile with `max` or `values` for them is refused.

### Limits

| Limit | Measured value |
| --- | --- |
| `board_length`, `board_width` | The longer and the shorter side of the outline |
| `board_thickness` | The thickness in the job file |
| `track_width` | Width of each track and arc. The thin lines and arcs that KiCad writes along the sides of a filled drawing are a part of its area and are not measured. At a filled polygon that crosses itself, a side can be outside of the area. Such a side is thin copper and is measured. A filled circle is measured with its diameter. |
| `clearance` | Distance between copper of different nets on one layer, and between two pieces of copper that are not connected |
| `hole_size`, `npth_hole_size` | Diameter of a hole with and without plating |
| `slot_width`, `npth_slot_width` | Width of a slot with and without plating |
| `via_diameter` | Copper diameter of a via |
| `annular_width`, `via_annular_width` | Least copper ring at a pad and at a via |
| `hole_to_hole`, `via_hole_to_hole` | Distance between the edges of two holes. The second one is for each pair with a via. |
| `hole_clearance`, `via_hole_clearance`, `npth_hole_clearance` | Distance from the hole edge to copper of another net |
| `inner_hole_clearance`, `inner_via_hole_clearance` | The same distance on inner layers |
| `edge_clearance` | Distance from copper to the board edge |
| `silk_line_width`, `silk_clearance` | Width of a legend line or diameter of a filled circle, and its distance to a mask opening |
| `plated_hole_tolerance`, `npth_hole_tolerance` | See below |
| `hole_position_tolerance` | Largest position error of a hole (`max`) |

The tolerance checks use the worst hole: the largest diameter (`plus`) at the end of the position tolerance. For a plated hole, that hole must stay in its copper pad. For a hole without plating, it must not touch copper. The check needs both the tolerance of the diameter and `hole_position_tolerance`.

## Rotation records

An assembler can have another zero position for a part than KiCad. A wrong rotation puts a part on the board in the wrong direction. Copperline corrects a rotation only from a record that a person reviewed. A part without such a record is listed as NOT CHECKED.

```json
{
  "schema": "copperline.rotation-records.v1",
  "assembler": "Name of the assembler",
  "records": [
    {
      "footprint": "SOT-23",
      "side": "top",
      "correction": 180,
      "pin": "1",
      "pin_angle": 135,
      "turns": "counterclockwise",
      "source": "The part model in the viewer of the assembler, with its date",
      "evidence": "With rotation 0, pin 1 is at the top left"
    }
  ]
}
```

- `footprint` is the name in the placement file. `value` is optional. A record with a value has priority over a record without one.
- `correction` is added to the rotation of KiCad, in degrees.
- `pin_angle` is the direction from the middle of the part to the pin when the assembler uses the rotation 0: 0 is right, 90 is up, seen from the top of the board. `turns` is the direction in which the assembler turns the part.
- Choose a pin that is not in the middle of the part and that has only one pad. Without pin 1 in another place, the record cannot find the direction.

To review a record, compare it with the model of the assembler. Run `check rotations`: it gives the assembler and the `digest` of each record. The digest includes the name of the assembler, so a review for one assembler is not valid for another one. Then add this member with your own name:

```json
"review": {"reviewer": "Your name", "date": "2026-12-23", "digest": "fnv1a64:..."}
```

After each change of the record the digest is another one, and the review is not valid. An agent must not write a review for a person. Copperline has no records of its own, because none is reviewed yet.

`export placement` writes a new file with the corrected rotations and the column names of JLCPCB. It never replaces a file. Its report lists the parts without a reviewed record; their rotation stays the same. It refuses a file that already has these column names, because a second correction gives a wrong rotation. Put the corrected file in the package in the place of the KiCad file, and give the same records with `--rotations`. The check then compares the corrected rotation with the board, and pin 1 with the record.

## Test access

The plan of the first tests lists each net that a test needs:

```json
{
  "schema": "copperline.test-access.v1",
  "probe_diameter": 1,
  "nets": [
    {"net": "GND", "method": "probe"},
    {"net": "LED_A", "method": "other", "evidence": "The LED is on when the net is good."}
  ]
}
```

For `probe`, a test pad, a plated pad or a via of the net must be at least as large as the probe, with an opening in the mask at the same place. A surface pad with a soldered part does not count, because a probe can press on a bad joint and hide its fault. For `other`, write how the test finds a fault of the net. Net names are the names in the Gerber files.

## Codes

| Code | Meaning | Next step |
| --- | --- | --- |
| `missing_file` | The package does not have this file. | Export the complete package again from the approved board. |
| `duplicate_file` | Two files of the package have the same function. | Remove the old file, or export the package to an empty directory. |
| `unexpected_file` | The file is not a part of a fabrication package. | Remove the file, or export the package to an empty directory. |
| `unreadable_file` | The file cannot be read completely. | Export the complete package again from the approved board. |
| `hash_mismatch` | The file is not the one in the package record. | Export the complete package again from the approved board. |
| `not_in_record` | The package record does not list this file. | Remove the file, or export the package to an empty directory. |
| `board_changed` | The package record is for other bytes of the board. | Export the complete package again from the approved board. |
| `job_mismatch` | The file and the Gerber job file do not agree. | Export the complete package again from the approved board. |
| `layer_order` | The copper layers are not a complete sequence from top to bottom. | Export the complete package again from the approved board. |
| `other_export` | The file comes from another project or revision, or it uses another origin. | Export the complete package again from the approved board. |
| `hole_missing` | No drill file has this hole of the netlist or the board. | Export the complete package again from the approved board. |
| `hole_extra` | The netlist or the board does not have this hole. | Export the complete package again from the approved board. |
| `point_without_copper` | The Gerber file has no copper at this pad of the netlist. | Look for exchanged or old Gerber files, then export the package again. |
| `point_missing` | The netlist does not have this pad of the board or the Gerber files. | Export the complete package again from the approved board. |
| `open_net` | The copper in the Gerber and drill files does not connect all pads of the net. | Complete the connection on the board, then export the package again. |
| `short_circuit` | The copper in the Gerber and drill files connects two nets. | Separate the nets on the board. If a net tie connects them, use --board to name the board. |
| `track_missing` | The Gerber file does not have this track of the board. | Export the complete package again from the approved board. |
| `fill_differs` | The Gerber file does not have this filled zone or teardrop of the board. | Export the approved board without a new zone fill, or approve the new fill. |
| `via_differs` | The drill or Gerber files do not have this via of the board. | Export the complete package again from the approved board. |
| `pad_differs` | The Gerber file does not have this pad of the board. | Export the complete package again from the approved board. |
| `copper_extra` | The Gerber file has copper that is not on the board. | Export the complete package again from the approved board. |
| `net_differs` | The net of this copper is not the net on the board or in the netlist. | Export the complete package again from the approved board. |
| `outline_missing` | The outline file does not have this line of the board outline with its width. | Export the complete package again from the approved board. |
| `outline_extra` | The outline file has a line that is not on the board, or a line with another width. | Export the complete package again from the approved board. |
| `opening_missing` | The mask or paste file has no opening at this pad or via of the board. | Export the complete package again from the approved board. |
| `opening_extra` | The mask or paste file has an opening that the board does not have. | Export the complete package again from the approved board. |
| `part_missing` | The placement file does not have this part of the board. | Export the complete package again from the approved board. |
| `part_extra` | The board does not have this part of the placement file. | Export the complete package again from the approved board. |
| `part_position` | The part has another position on the board. | Export the complete package again from the approved board. |
| `part_side` | The part is on the other side of the board. | Export the complete package again from the approved board. |
| `part_rotation` | The part has another rotation on the board. | Export the placement file again. When there are rotation records, use export placement to correct it. |
| `part_not_fitted` | The board says that this part must not be in this file, but the file has it. | Export the file without the parts that are not fitted. |
| `part_value` | The part has another value or footprint on the board. | Export the complete package again from the approved board. |
| `pin_1_mismatch` | The rotation and its record do not put pin 1 on the pad of pin 1. | Compare the record with the part model of the assembler, then correct and review the record. |
| `bom_part_missing` | The BOM does not have this part of the board. | Export the BOM again. |
| `bom_part_extra` | The board does not have this part of the BOM. | Export the BOM again. |
| `bom_field_empty` | A necessary field of the BOM is empty. | Complete the field in the schematic, then export the BOM again. |
| `bom_footprint` | The BOM and the placement file have different footprints for this part. | Export the complete package again from the approved board. |
| `bom_quantity` | The quantity of the BOM row is not the number of its references. | Export the BOM again. |
| `no_test_access` | No open test pad, plated pad or via of this net is large enough for a probe, or the package does not have the net. | Add a test point, or record another method that finds the fault. |
| `below_limit` | The value is below the limit of the fabrication profile. | Change the board, or use a profile of a process that can make it. |
| `above_limit` | The value is above the limit of the fabrication profile. | Change the board, or use a profile of a process that can make it. |
| `not_offered` | The fabrication profile does not offer this value. | Change the board, or use a profile of a process that can make it. |
| `outside_board` | The object is outside the board outline. | Change the board, or use a profile of a process that can make it. |
| `open_outline` | The board outline is not one closed line. | Close the outline on the Edge.Cuts layer, then export the package again. |
| `content_differs` | The file has other content in the second export, not only another date. | Look for a change of the board, the settings or the KiCad version between the exports. |
| `not_run` | The check did not run. | Correct the other findings first. |
| `nothing_examined` | The package has no object for this check. | Make sure that the package is complete. |
| `missing_input` | The check needs an input that is not there. | Give the named input. |
| `missing_limit` | The fabrication profile does not state this limit. | Ask the fabricator, then add the limit with its source to the profile. |
| `blocked_by_file` | The check needs a file that is missing or cannot be read. | Correct the named file first. |
| `clear_image` | A Gerber file removes material from its image. Copperline does not calculate such an image. | Examine the named file in a Gerber viewer. |
| `outline_form` | The outline file has an area or a flash. KiCad writes an outline only with lines and arcs. | Remove the filled shape from the layer Edge.Cuts, then export the package again. |
| `arc_radius` | The board has an arc with a radius of about 2 m or more. KiCad cannot write its middle, so the arc in the file is another one. | Use a straight line for this arc, then export the package again. |
| `rounded_coordinates` | The Gerber file has fewer than 6 decimals, so it cannot be equal to the board. | Export the Gerber files with a precision of 6. |
| `copper_graphics` | The board has drawings on a copper layer. Copperline does not compare them. | Examine the drawings in a Gerber viewer. |
| `copper_shape` | The check cannot decide if the image of the pad has its shape, for example near a curve or with pieces that overlap. | Compare the pad with its image in a Gerber viewer. |
| `opening_graphics` | The board has drawings on a mask or paste layer, or a least width of the mask. Copperline does not compare them. | Examine the openings in a Gerber viewer. |
| `opening_size` | The opening does not have the size that the margins of the board give. | Look for a design rule with another margin, and examine the opening in a Gerber viewer. |
| `legend_position` | No line of the legend on the board is at its place in the file. | Compare the legend with the copper in a Gerber viewer. |
| `unknown_rotation` | No rotation record covers this part. | Compare the part with the model of the assembler, then add a reviewed record. |
| `rotation_not_reviewed` | The rotation record of this part has no valid review. | Compare the record with the part model of the assembler, then review it. |
| `no_pin_direction` | The part has no pad of the pin in the record, or the pad is in the middle of the part. | Name another pin in the rotation record. |
| `limit_reached` | The package is larger than a documented limit of this check. | Use another tool for this check. |
| `no_kicad_proof` | The package has no proof of the ERC, the DRC, the unrouted connections and the schematic parity. | Do these checks in KiCad before you release the package. |

## Limits of the check

The check has these fixed limits. A package that is larger gives `limit_reached` or `unreadable_file` and never a pass.

| Item | Largest number |
| --- | --- |
| Files, and size of one file | 128 files, 64 MiB |
| Length of a name in a Gerber file | 255 bytes |
| Copper layers | 64 |
| Apertures, and aperture macros, of one Gerber file | 1,024 and 1,024 |
| Gerber objects, and points of them, in all layers | 524,288 and 4,194,304 |
| Steps of the searches for names and apertures in all files | 1,000,000,000 |
| Names of nets, parts and pins, together | 4 MiB |
| Selections of a tool in one drill file | 65,536 |
| Text of all aperture macros that the apertures use | 512 MiB |
| Holes, and points of the netlist | 65,536 and 131,072 |
| Lines of the outline, and straight sides of the outline of the board | 8,192 and 131,072 |
| Placed parts, and rotation records | 16,384 and 1,024 |
| Size of a profile, record or plan | 256 KiB |
| Objects near one place in one search | 65,536 |
| Steps of all searches of one check | 1,000,000,000 |

A pad with more than 131,072 edges, or with more than 4,096 edges on one line, gives NOT CHECKED with `copper_shape` or `opening_size`.

Many objects at one place need very many steps. The limit of the steps ends such a check. The complete command then takes about 10 seconds, and more when the files are near their largest size. The demo board of KiCad that needs the most, `jetson-agx-thor-baseboard`, uses 54 percent of the steps. A board with four filled planes and 2,500 vias of two nets needs 26 percent, and one with 4,900 vias needs 60 percent.

The check does not find these faults:

- **Size of openings:** an opening of another shape or size gives NOT CHECKED with `opening_size` and the name of the pad, and not a failure, because a design rule of KiCad can also change it. Copperline does not read these rules.
- **Very large margins:** the check uses each margin as KiCad reads it, also a large negative one. KiCad then makes no opening. When a margin gives an opening of more than 1 m, or when a ratio is not a number that KiCad can use, the opening is NOT CHECKED with `opening_size`.
- **Joined openings:** with a least width of the mask on the board, or with drawings on a mask or paste layer, KiCad writes areas that Copperline does not compare. The check gives `opening_graphics`.
- **Contents of the 3D model, the assembly drawing and the picture:** the check looks only at the first bytes of the format.
- **Contents of the legend:** only the place of the legend is compared. A wrong text is not found.
- **Order numbers:** the number of the part at the supplier is only checked for an empty field.
- **Unused layers:** when the board removes the copper of a via or pad from layers without a connection, the check does not know which layers have one. Missing copper on such a layer is found only when the connection is open.
- **Without the board:** a wrong slot length, a missing hole that has only an opening of the mask, and a pad that is missing on only one layer, are found only with `--board`. When the files of two inner layers have exchanged content, only the check `copper` can find it, so the result has `ok` with the value `true` and `copper` is NOT CHECKED. The netlist does not have a hole that has only an opening of the mask, and it does not say that a plated hole has no copper. Without the board, such a hole gives NOT CHECKED. Without the board, a net tie gives `short_circuit`. When a complete outer row of a regular grid of holes is missing in the drill files, the check finds this, but the report can name the row on the other side.
- **Small turns:** a record and pin 1 agree when the directions differ by less than 20 degrees.
- **Origin of the netlist:** KiCad writes the netlist relative to the drill origin of the board, also when the other files are absolute. Copperline finds this origin with the holes, with the pads, and with `--board`. All pads can have one common offset, so without a hole and without `--board` the pads can support a pass, but never a failure. Then `drill` and `connections` are NOT CHECKED in these cases: a point is not in the copper with its name, for example after a pad moved, or two pads have the same first 6 characters of the reference and 4 of the pin. `drill` then compares only the number of the holes. The result is the same when the board has another drill origin now and does not have the pads of the package. Use `--board` with the drill origin of the export.
- **Holes of 25.4 mm or more:** the netlist has one number for all of them, so only `--board` shows a wrong diameter.
- **Long net names:** KiCad 10.0.9 writes only the last 58 characters of a net name to the netlist. For a longer name, the check compares only these characters of the netlist. The Gerber files have the complete name.
- **Unusual references:** a reference with a space or a comma, or one like `A1-A4`, reads as another reference or as a group in the BOM. Such a part gives a failure.
- **Track to one piece of a free pad:** when a free pad has pieces that are apart, a track to a piece without the anchor gives `open_net`. KiCad 10.0.9 does not report a missing connection there, but it reports `padstack_invalid` for such a pad.
- **Holes of parts that the check cannot separate:** the check permits copper of the same pin near a hole of the pin. For this it must know the part. Without `--board`, or when two parts have the same reference, `hole_clearance` is NOT CHECKED with `missing_input` when copper is too near to such a hole.
- **The net `N/C`:** KiCad writes the name `N/C` in the copper files for an object without a net. When a net has this name, nobody can see the difference there. The board shows such a net, and the netlist shows it with an alias. Then `connections`, `copper`, `clearance` and the checks of the distance from a hole are NOT CHECKED with `missing_input`. Give the net another name.
- **Drill files with a minimal header:** the check needs the complete header. A file from `--excellon-min-header` is refused, and the message names this option.
- **Holes without a real diameter:** KiCad writes a diameter of less than 0.0005 mm as 0.000, and the drill file is refused. The demonstration board `RoyalBlue54L-Feather` has 183 vias with a hole of 0.00001 mm, so it fails. This is correct, because nobody can drill such a hole and the file does not have its diameter. The DRC of KiCad reports `drill_out_of_range` there.
- **Two parts with one reference:** two parts with the same reference, for example `REF**`, or a part without a reference, make the placement file unreadable. Give each part its own reference, or exclude it from the placement file.
- **Drill files in inches:** their steps of 0.00254 mm can give a wrong failure. Export in millimetres.
- **Values of the JLCPCB page without a check:** the distance between two surface pads, the advice of 0.1 mm between a pad and a track, the distance of 0.09 mm from a mask opening to a track, the least size of a pad, the rules for filled vias, the pad ring of a hole without plating, the length of a slot, the tolerance of a slot without plating, the least height of a legend text, coils and hatched areas, press-fit holes, and the processes for HDI, blind slots and back drills. A blind or buried via is judged with the limits of a normal via.
- **Thick boards:** JLCPCB offers a thickness of 2.5 mm and more for 12 and more layers. The profile does not have these values, so such a board gives `not_offered`.
- **Mask bridges:** the width of the mask between two openings.
- **One net:** the distance between two tracks of the same net, and the least width of a filled zone or a filled drawing.
- **Back drills:** the check does not support them. The reader refuses their drill files. A counterbore or a countersink gives `copper_graphics`.
- **Special edges:** castellated holes, V-cuts, milled plated edges and panels.
- **Drawings on copper:** text and lines on a copper layer give `copper_graphics` when the comparison cannot explain copper. The connection and distance checks include them.
- **Text, filled shapes and target marks on the outline layer:** text, a target mark and a dashed line give failures, also in a good package. A filled shape gives `outline_form`.
- **Net ties:** all pads of a net tie count as one group. The check does not read which of them the footprint connects.
- **Small differences of the outline:** a difference of less than 0.0015 mm at a straight line, of less than 0.002 mm at an arc or a circle, and of less than 0.0075 mm at a Bézier curve is not found. At a radius of more than 50 mm, 1/200,000 of the radius is added. `outline` does not find a line that is in the file two times, because it cuts the same edge. But such an outline is not one closed line, so `edge_clearance` fails with `open_outline`.
- **Arcs in the shape of a free pad:** KiCad does not always draw the arc through the three points of the board. It draws the arc from its two ends and from the distance of its mid point to the line between them. So the place of the mid point along this line has no effect. When the mid point is very far from the middle of the arc, KiCad can draw the other part of the circle. When the arc ends at its start, KiCad draws only a dot. The check calculates the same shape, so the files of KiCad pass. It does not say that KiCad draws another arc than the three points give. This occurs only when the mid point is not in the middle, for example in a board from another tool.
- **Large arcs in a free pad:** at some places, KiCad draws the edge of a pad with large arcs 0.006 mm to 0.007 mm away from the arcs, which is a little more than the tolerance. A correct file can then give `pad_differs`. This occurred in 3 of 1,600 random pads with up to three large arcs.
- **Arcs that are almost straight:** KiCad calculates the middle of each arc when it reads the board. When the three points are on one line, or when a coordinate of the middle is more than about 2.147 m from 0, the arc becomes a straight line. So the place and the direction of the arc count, and not only its radius. The check does the same calculation, and it accepts a straight line only for such an arc. This applies to tracks, to the outline, and to the shapes of a free pad. A track is also a straight line when its radius is 1.0737 m or more, when its angle is less than 0.1 degrees, or when it is shorter than 0.0001 mm.
- **Arcs that KiCad cannot write:** in a polygon, an almost straight arc stays an arc, but KiCad writes another middle for it. The same occurs when the middle is more than about 2.147 m from the start of the arc. The files then have an arc that can be some 0.001 mm away from the board. The check gives NOT CHECKED with `arc_radius` for the outline, and with `copper_shape` or `opening_size` for a pad. When the middle in the file is outside of the limits of the reader, the file gives `unreadable_file`.
- **Arcs with two radii:** an arc must have the same distance from its middle to its start and to its end. The reader refuses the file when the two distances differ by more than 0.001 mm. Only the arcs of the entry above, which are at most 0.01 mm high, can have a larger difference.
- **Vias without a setting:** when the board does not say if the mask covers its vias, a via with an opening and a via without one are both correct.
- **Other fields of the netlist and the job file:** the check does not compare the size, the rotation, the mask code and the name of a pad in the netlist. In the job file, it does not compare the board size, the design rules and the materials.
- **Electrical faults of the design:** the netlist of the package comes from the board. The proof against the schematic is a later part.

Copperline refuses each Gerber and drill file with a form that KiCad 10 does not write: see [Accepted forms](#accepted-forms). A copper, mask, paste, legend or outline file with a clear image (`%LPC*%`), or with the wrong polarity in its attributes, is read, but its image stays NOT CHECKED with the code `clear_image`.

The check does not replace a look at the files in the viewer of the fabricator before you pay.
