# Test helpers of T19 (#71)

These are the scratch tools behind the evidence for pull request 133. They are not reviewed code and not part of the product. Many of them have absolute paths of the machine that made them, so change the paths first. They need Python 3 and, except for `pf` and `search`, KiCad 10.0.9 with `pcbnew`. Run only one `pcbnew` script at a time, because several can crash.

- `kicad-boards/`: make random boards with `pcbnew`, export them with `kicad-cli` and look at the result of `check package`. These found the most defects.
- `mm/one.sh`: export one board with the absolute origin and with the drill origin. Both results must be equal.
- `faults/flt.py`, `faults/sweep.py`: damage correct packages in known ways and check that each one is found.
- `search/pt2.c`: the random test of pads with a common offset with 60,000 rounds. `pt3.c` is the same with dense boards and 30,000 rounds. Both are old copies of `engine/tests/test_fab_check.c`: take the newest file and increase the number of rounds.
- `search/mut10.py`: change one line of the code at a time and check that the unit tests fail.
- `search/rmp.sh`, `search/fgn.sh`: remove the plated drill file, or use the netlist of another board. Neither may pass.
- `pf/pf.py`: random damage of the files, to find crashes and output that is not valid JSON.
- `kicad-snap/snap5.py`: compare the results of two versions of the program on many boards.
- `cases/`: run the CTest cases of this part without CTest, and measure the coverage.
- `review-16/`: the board and scripts of the open finding of the sixteenth review.
