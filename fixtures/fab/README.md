# Fabrication fixtures

These files are test data. The boards, the fabricator, the assembler and the reviewer in them do not exist. Do not order the boards.

| Files | Content |
| --- | --- |
| `fab-mini.kicad_pcb`, `mini/` | A board with four copper layers, and its complete package |
| `fab-round.kicad_pcb`, `round/` | A round board with cutouts and a net tie. Its files use the drill origin of the board. There is no drawing, 3D model or picture. |
| `fab-pads.kicad_pcb`, `pads/` | A board with all shapes of pads, a teardrop and the part R2 that is not fitted. There is no drawing, 3D model or picture. |
| `fab-margins.kicad_pcb`, `margins/` | A board with six copper layers, blind and buried vias, margins of the mask and the paste, holes without copper, free pad shapes with arcs, curves and rings, and a net tie with pads that overlap. There is no drawing, 3D model or picture. |
| `fab-arcs.kicad_pcb`, `arcs/` | A board with pads that have cut and round corners, filled drawings with arcs, and arcs that are almost straight. There is no drawing, 3D model or picture. |
| `fab-pins.kicad_pcb`, `pins/` | A board with more than one pad for one pin: a thermal pad with vias and a mounting hole with a ring of vias, both without a connection, and the same hole with a net. It also has free pads with several shapes. There is no drawing, 3D model or picture. |
| `fab-limits.kicad_pcb`, `limits/` | A board with values and arcs at the limits of KiCad: a paste margin of -1518.49 mm, a ratio of 1e-05, arcs with a radius of 1 m to 2.2 m in the outline, the tracks and a pad, and a circle that is an arc. There is no drawing, 3D model or picture. |
| `fab-strips.kicad_pcb`, `strips/` | A board with two free pads. The two lines of the pad U1.1 overlap by 0.005 mm. The pad U2.1 has a curve and a negative margin. There is no drawing, 3D model or picture. |
| `fab-pieces.kicad_pcb`, `pieces/` | A board with one part and seven pads. The lines of U1.1 overlap by 0.004 mm. The lines of U1.2 cross with an angle of 0.01 rad. U1.3 has two shapes that are apart, and U1.4 of another net is at its middle (a net tie). U1.5 and U1.6 have an arc whose mid point is not in the middle, and the arc of U1.7 ends at its start. There is no drawing, 3D model or picture. |
| `pieces-areas-F_Cu.gtl` | The top copper file of the same board with the option `--disable-aperture-macros` |
| `strips-other-F_Paste.gtp` | The paste file of the same board when the two lines of U1.1 have a gap of 0.0005 mm. It is a wrong file for `fab-strips.kicad_pcb`. |
| `random/` | Six random boards with all shapes of pads and their packages, without a drawing, 3D model or picture. The program `copperline-fab-random` makes them: `margins` with seed 1301 and style `mi`, `no-holes` with seed 1303 and style `hoc`, `areas` with seed 1304 and style `dm`, `doubles` with seed 1306 and style `dco`, `seams` with seed 1307 and style `ns`, and `open-pins` with seed 1308 and style `n`. The files of `areas` have the option `--disable-aperture-macros`. |
| `profile-strict.json` | A profile with each limit a little above the board `fab-mini` |
| `profile-no-tolerance.json` | The same without the tolerance of plated holes, and with limits that the board meets |
| `rotations.json`, `access.json` | Rotation records and a test plan for `fab-mini` |

The boards are Copperline's own work, with the licence of this repository. KiCad 10.0.9 wrote the exports on 23 December 2026 with the commands in [Export the files](../../docs/fabrication-check.md#export-the-files). The BOM files are written by hand in the format of KiCad, because the boards have no schematic. The test `installed_fab_real_kicad` exports `fab-mini` again and compares it with `mini/`. The files in `random/` and `pins/` are from 25 and 26 December 2026. `installed_fab_random_kicad` and `installed_fab_pins_kicad` make and compare them again. The files in `limits/`, `strips/` and `pieces/` and the files `strips-other-F_Paste.gtp` and `pieces-areas-F_Cu.gtl` are from 26 December 2026, and `installed_fab_limits_kicad` compares the three packages again.
