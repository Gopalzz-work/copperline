# Fabrication check

## Added

- Added `copperline check package`. It reads the Gerber X2, drill, netlist, placement and BOM files of a board again and compares them with each other, with the board and with the limits of the fabricator. It also compares the place and the size of the openings of the mask and the paste, the nets, and the parts that are not fitted. It finds a missing, old, exchanged or changed file by name. [Issue #71](https://github.com/Gopalzz-work/copperline/issues/71).
- Added the profile `profiles/fab-jlcpcb.json` for JLCPCB FR-4 boards, and custom profiles for other fabricators. A limit without a value is NOT CHECKED. No value comes from another profile.
- Added rotation records with a review by a person, and `copperline export placement`, which corrects only the parts with a reviewed record.
- Added `copperline check same-package`, `check fab-profile` and `check rotations`.
- Added the fuzz modes `fab-gerber`, `fab-drill`, `fab-netlist`, `fab-table` and `fab-profile`.

## Not included

The export of the package with its record, and the proof of the ERC, DRC, unrouted connections and schematic parity, wait for the KiCad runner. Until then, `check package` always has one open check, `kicad_proof`, and ends with exit code 3.

## Documents

| Question | Read |
| --- | --- |
| How do I check the files for the fabricator? | [Fabrication check](../fabrication-check.md#commands) |
| How do I use another fabricator? | [Custom profile](../fabrication-check.md#write-a-custom-profile) |
| How do I correct a rotation? | [Rotation records](../fabrication-check.md#rotation-records) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/fab.md) |

## Manual C review

Reviewed files: `gerber_*.c`, `drill_read.c` and `fab_*.c`. The review used the Power of Ten rules and the CERT C and MISRA C guidance of the project. It is a review by an agent and does not establish compliance.

### One static object of 209 MiB

- **Rule:** no dynamic memory (Power of Ten rule 3).
- **Decision:** `CpFabWork` in `fab_cli.c` is one static object. A demo board of KiCad has 26,000 copper objects, and the limits permit 524,288 objects with 4,194,304 points.
- **Risk:** a program with too much static memory cannot start on Windows. The system gives real memory only to the parts that a command uses.
- **Next step:** move the object to `command_storage.h` when that file is in this branch. It is one line.

### Other findings

| Subject | Review result |
| --- | --- |
| Recursion and loops | No recursion. Macro expressions use a stack of fixed size. Many objects at one place can need the square of their number, so all searches of one check share a limit of 1,000,000,000 steps. Each measurement of a shape or of two edges counts its own steps, and a search stops when the limit is reached. The searches for names and apertures in the files have a second limit of the same size. When there is no place for a name, all checks that use names give `limit_reached`. The text of the macros has a limit of 512 MiB, because each aperture reads its macro again. The outline comparison has its own limit. After a limit, the checks give `limit_reached` and never a pass. |
| Assertions | The code has no assertions (Power of Ten rule 5). Each function returns an error for wrong input instead, and the tests give these errors. |
| Integer safety | Coordinates are at most 1 m, and the middle of an arc is at most 1 km away. All differences and products use 64 bits or `double`. A number with too many digits is refused. |
| Floating point | Distances use `double`. A value fails only when it is more than 0.001 mm out of a limit, which is much more than the rounding error. |
| Pointers and strings | Readers use offsets into one buffer with a known length. The readers of the Gerber, drill, netlist, CSV and profile files were fuzzed. The comparison of a package ran with 14,800 packages with random damage and the same sanitizers. A second search made one small change at a time in the four fixture packages, 27,000 in all, and an agent looked at the changes that gave the same report. All truncated lengths of the fixtures ran with the address and undefined behaviour sanitizers. |
| Files | The check only reads. `export placement` creates a new file through the existing directory-handle functions and never replaces one. |
| Untrusted input | A package can come from another person. Each fixed limit gives a failure or NOT CHECKED, never a pass. |

### Analyzer exceptions

| Exception | Reason |
| --- | --- |
| `bugprone-easily-swappable-parameters` at functions with two neighbouring numbers, such as a layer and an object | The names and the callers show the order. A structure for two numbers makes the code longer and does not help the reader. |
| `cppcoreguidelines-avoid-non-const-global-variables` for the one static object | See above. |

### Shared source

`sha256.c` and `sha256.h` are byte copies of the Phase 1 files from commit aad4e4b. When Phase 1 with these files is merged into this branch, keep the Phase 1 files and remove `sha256.c` from `engine/parts/fab.cmake` and `engine/coverage/fab.json`.
