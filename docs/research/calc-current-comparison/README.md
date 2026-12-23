# Comparison programs for the board current and heat calculators (#70)

**Unfinished helper programs from the handoff of 2026-12-23. No review covers them, and no check runs them. Remove this directory before pull request #107 is merged, or move it to a place that the project wants.**

They found most of the real defects of `engine/src/calc_copper*.c`. Repeat the programs in `random` after each change of `calc_copper_peak.c`, `calc_copper_join.c`, `calc_copper_thin.c` or `calc_copper_sheet.c`.

```sh
docs/research/calc-current-comparison/build.sh random/thy.c /tmp/thy && /tmp/thy 1 150
```

| Program | Arguments of the last run | Reference | Result on 2026-12-23 |
| --- | --- | --- | --- |
| `random/thy.c` | `1 150`, `1001 150`, `2001 150`, `3001 150` | Number of squares: a thin track beside a wide way | 370 right, 202 NOT CHECKED, 0 outside |
| `random/thn.c` | `101 60` | The same, with a long track in series | 30 right, 22 NOT CHECKED, 0 outside |
| `random/thn3.c` | `1 60` | The same, thinner tracks and longer ones in series | 30 right, 30 NOT CHECKED, 0 outside |
| `random/thn4.c` | `1 60`, `1001 80` | The same, tracks of 0.01 to 0.03 mm and large windows | 74 right, 65 NOT CHECKED, 0 outside |
| `random/slr.c` | `1 400`, `1001 400` | Formula for a crack: 2 to 5 slits | 788 right, 12 NOT CHECKED, 0 outside |
| `random/sl2.c` | none | The same, 810 regular drawings | 808 right, 2 end 0.2 % and 0.9 % too low |
| `random/two.c` | `.1`, `.3` (the target) | Exact values of a bend and a neck | It prints only failures: none |
| `random/two_holes.c` | `1 100`, `1001 100` | Half of the current in each of two equal holes | 200 right |
| `random/mea.c` | `1 60` | Number of squares of a winding track (voltage) | 120 right |
| `random/cor.c` | `101 130`, `1101 130`, `2101 130` | A fine solution of the same solver: corners and slits | 1170 right |
| `random/dval.c` | `1 67`, `71 67`, `141 67` | A fine solution of the same solver: bends | 402 right |
| `random/fuzz.c` | `51000 80`, `52000 80`, `53000 80`, `72000 80` | Three solutions of each drawing must agree | 0 bad |

All of them together need about 70 minutes with 3 processes. `slit.c` is a part of `slr.c` and `sl2.c`. If the third argument of the `th*` programs is `x`, they print each drawing.

`references` has the Python programs for the reference values in `test_calc_copper_density.c` and `test_calc_copper_necks.c`: conformal map, finite differences and the integral at the end of a slit. They do not use the solver.

`boards` has the programs for the comparison with the two TI reference designs (F4). The licences of the boards do not permit a copy of them or of the exported text file in Git. Import the Altium file with `kicad-cli pcb import --format altium`, export it with `python3 -I export.py board.kicad_pcb out.txt` (KiCad's Python), then:

- `drop out.txt 30` for TIDA-00795,
- `MID=1 heat out.txt 30` and `MID=1 heat out.txt 25` for TIDA-020065 with the middle of each input, and without `MID` with all tolerances.

The boards, found on 2026-12-23:

| | TIDA-020065 (temperature) | TIDA-00795 (voltage) |
| --- | --- | --- |
| Guide | <https://www.ti.com/lit/pdf/tiduf43>, thermal images on page 20 | <https://www.ti.com/lit/pdf/tidubk1>, table 5 on page 27 |
| Layout | <https://www.ti.com/lit/zip/TIDMD71>, `Smart_Fuse.PcbDoc` | <https://www.ti.com/lit/zip/TIDCC04>, `TIDA-00795_PCBLayout.PcbDoc` |
| SHA-256 of the zip | `42ae981c6978cde6f76388585498a39a5fe444b16d83dca62868a397a9ac3360` | `2fbff1dc6d1d33eab2d65966d2440c7df2cdb508ff37296cced2abfd8fcccf71` |
| Copper | 4 layers, 71/36/36/71 um, board 1.585 mm | 2 layers, 70 um, board 1.66 mm |

Do not fill the zones again after the import: the clearance setting is lost. The marked spots of the thermal images are at (149.5, 104.8) mm for 25 A and at (145.4, 106.5) mm for 30 A in the imported board. The text of the guide says a rise of 55.5 degC, but its image gives 50.5 K.
