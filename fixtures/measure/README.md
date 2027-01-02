# Boards for the layout measurements

These boards were made for Copperline with the Python interface of KiCad 10.0.9. KiCad filled the zones and saved the files. The footprints come from the library of KiCad 10.0.9, without silkscreen and 3D models. The boards are no useful circuits.

| File | Content |
| --- | --- |
| `heat-pads.kicad_pcb` | Twelve parts with a thermal pad, each in its own zone of 39 mm x 29 mm: footprints with thermal vias, footprints with a larger pad on the back, tabs with a lead of the same number, and a tab above a power area in a ground plane. |
| `openings.kicad_pcb` | Two ground planes with clearance holes: single vias, rows of vias, a ground via at distances from 0.75 mm to 1.4 mm beside a signal via, a trace of the ground net or of another net in the hole, an unplated hole, and power areas with ground vias. Traces, crystals and a feedback trace are above these holes. |

`engine/tests/test_measure_fixtures.c` has the expected values. Do not edit the files by hand: change a copy in KiCad, fill all zones and save it.
