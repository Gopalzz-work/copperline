# Recognition fixtures

These boards test the [recognition of circuits](../../docs/circuit-recognition.md). They were made for Copperline. They contain no third-party design and use the license of this repository. KiCad 10.0.9 saved them with `kicad-cli pcb upgrade --force`.

| File | Use |
| --- | --- |
| `common-circuits.kicad_pcb` | One board with each kind of circuit. Its parts have no stated limits and no schematic. |
| `look-alikes.kicad_pcb` | Circuits that look like one of the kinds and are not. The sheet name of a net, such as `/d9/`, is the number of the circuit. |
| `common-circuits.txt`, `look-alikes.txt` | The correct matches of each board, sorted. A line that starts with `?` is a possible match. A person or agent wrote the intended circuits first and compared the lists with them. |
| `circuit-obligations.txt` | Each obligation of each small circuit in `engine/tests/recognise_cases.c`, with all its objects. The first lines say how to read it. |
| `demo-boards.txt` | The number of matches on each KiCad demonstration board: board, kind, matches, possible matches. The line `obligations` has the number of proposed obligations. `.github/checks/board-recognition.sh` compares it. |

The boards are test data. They are not useful circuits, and their parts are not routed.

The parts of `look-alikes.kicad_pcb` come from the circuits in `engine/tests/recognise_cases.c`. The unit tests use those circuits also without a board file, one by one.

To change a board, edit a copy in KiCad 10.0.9 or later and save it. Then examine each new or lost match and update its list. Do not copy the output of the program into a list without that examination.
