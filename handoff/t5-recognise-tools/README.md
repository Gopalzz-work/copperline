# UNFINISHED: working scripts for ticket #57

These scripts are not reviewed, not part of the product, and the next commit removes them. Copy this directory out of Git to use them.

They have fixed paths: `/tmp/k/wt` was the checkout, `/tmp/k/build` was a CMake build of it, and `/tmp/k/w` had these scripts (`c5` to `c10` and `mut5` directly below it). Change the paths first. `/tmp/k/build` must be a build of the same revision, or the link step fails. The scripts need Linux, gcc, Python 3 and, for `library-checks`, the symbol and footprint libraries of KiCad 10.

| File | Use |
| --- | --- |
| `bt3.sh` | Builds the unit test with the address and undefined-behaviour sanitizers and runs it |
| `show3.sh` with `show.c` | Builds a program that prints the matches and obligations of a `.kicad_pcb` or of a short board text. Run `bt3.sh` first |
| `tidy3.sh` | Runs clang-tidy on the `recognise*.c` files |
| `fill.py` | Writes the found matches into new circuits of `recognise_cases.c` that have the result `X0` to `X9` or `Y`. Read each result: the script does not know if it is correct |
| `mutations/m6.py [first] [name...]` | About 225 changes of a rule on purpose. Each must make a test fail. `rc 0` is a change that no test sees. `NOT FOUND` is an entry that no longer fits the source |
| `library-checks/` | Typical circuits made from the pin names in KiCad's libraries. `c10/lib.sh` writes `*.log`. Compare these with the `*.prev` files |
| `review-boards/boards/` | Short board texts that the independent reviews made. Large generated texts are left out |
| `review-boards/evidence.md` | The evidence that the seventeenth review got for `4c42b69a`. The handoff on #57 has the newer state |
