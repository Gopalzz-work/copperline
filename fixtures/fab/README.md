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
| `random/` | Six random boards with all shapes of pads and their packages, without a drawing, 3D model or picture. The program `copperline-fab-random` makes them: `margins` with seed 1301 and style `mi`, `no-holes` with seed 1303 and style `hoc`, `areas` with seed 1304 and style `dm`, `doubles` with seed 1306 and style `dco`, `seams` with seed 1307 and style `ns`, and `open-pins` with seed 1308 and style `n`. The files of `areas` have the option `--disable-aperture-macros`. |
| `profile-strict.json` | A profile with each limit a little above the board `fab-mini` |
| `profile-no-tolerance.json` | The same without the tolerance of plated holes, and with limits that the board meets |
| `rotations.json`, `access.json` | Rotation records and a test plan for `fab-mini` |

The boards are Copperline's own work, with the licence of this repository. KiCad 10.0.9 wrote the exports on 23 December 2026 with the commands in [Export the files](../../docs/fabrication-check.md#export-the-files). The BOM files are written by hand in the format of KiCad, because the boards have no schematic. The test `installed_fab_real_kicad` exports `fab-mini` again and compares it with `mini/`. The files in `random/` and `pins/` are from 25 and 26 December 2026. `installed_fab_random_kicad` and `installed_fab_pins_kicad` make and compare them again.
