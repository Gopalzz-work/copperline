# Board fixtures

These boards were made for Copperline. They contain no third-party design and use the license of this repository. The directory name is the `profile_id` of the board format in `profiles/`.

| File | Source |
| --- | --- |
| `kicad-10/current/all-objects.kicad_pcb` | A board with every object type. KiCad 10.0.8 saved it with `kicad-cli pcb upgrade --force`. |
| `kicad-10/current/zone-defaults.kicad_pcb` | A small board with zone defaults and a small embedded file. KiCad 10.0.8 saved it with `kicad-cli pcb drc --refill-zones --save-board`. |
| `kicad-10/legacy/legacy-items.kicad_pcb` | A board, written by hand, with the items that KiCad 10 reads and does not write. KiCad 10.0.8 accepts it. |

The boards are test data for the file format. They are not useful circuits. Do not edit a board in `current` by hand: change a copy, let KiCad save it, and run `ctest -R unit_board_fixtures`. See [how to add a KiCad version](../../docs/kicad-board-format.md#add-a-kicad-version).
