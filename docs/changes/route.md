# Local router

## Added

- Added the search and the clearance check of the local router. It connects the copper of one net with tracks at multiples of 45 degrees and vias, keeps the clearance to all copper, holes, edges and areas, and never uses a smaller width than the rule. When a net cannot be routed, the result has the best part, the objects in the way and the reason. In case of doubt, no answer is a success: a check that measured nothing is `CP_ROUTE_FAULT_NOT_CHECKED`, a reason says that there is no way only after a complete search, and a list of objects is known only after a second run without them. No command uses it yet. [Issue #66](https://github.com/Gopalzz-work/copperline/issues/66).

## Documents

| Question | Read |
| --- | --- |
| How does the local router work, and what can it not do? | [Local router](../local-router.md) |
| How do I use it in C? | The comments in `engine/src/route.h` |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/route.md) |

## Manual C review

This review is for `route.c`, `route_*.c` and their headers. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Memory | No allocation. The caller supplies the memory, and `cp_route_reserve` gives parts of it after a check of the size and with the alignment of each type. When it is too small, the search takes a coarser grid or ends with a reason. There is no static data that can change. |
| Limits before work | `cp_route_input` checks all counts, sizes, layers, groups and points first. `unit_route_sizes` shows that a refused input does not change the memory. |
| Recursion and loops | No function calls itself, and there are no function pointers. The number of steps of a search is limited to four times the number of states. The proof that a place is closed visits each point of its grid one time. The attempts of one connection, the changes for vias that are too near and the connections of one net have constant limits. The proof for the list of objects runs the connections again, at most four times. It is not a recursion: the second run does not explain its result. |
| Stack | The deepest path is far below the limits (GCC 13.3.0, `-O3`, `stack-use.sh`). |
| Integer safety | Coordinates are at most 1 m, and each point is checked before use. Differences and products use 64 bits. The costs of a search use 24 bits, and a cost above this limit stops the search with a reason. |
| Floating point | `double` gives distances and the marks on the grid. The search accepts a distance that is at most 0.01 nm too small, because that is within the error of the calculation. The last decision about each clearance is in `cp_geom_distance`. The tracks of 40 random boards are equal with GCC and Clang, on x64 and on emulated ARM64, with and without joined multiply and add instructions (version of 2026-12-23), and with GCC, Clang and MSVC on x64 (this version). |
| Indices | The numbers of points, states, layers, ends and items come from counts that the input check limits. CP_BOARD_NONE marks a missing one, and each use checks it. |
| Output | The arrays of the caller have a capacity, and the router checks it before each write. A route that the second calculation refuses is removed from the result. |
| Suppressions | Only `bugprone-easily-swappable-parameters`, for small functions with two numbers of one type. The tests find an exchange. |
| Exceptions | Power of Ten rule 5 (assertions): the code has none. The checks of the input and `cp_route_check` take their place. |
| Evidence | The `unit_route` cases, ASan and UBSan runs, clang-tidy and Cppcheck. [Evidence](../local-router.md#evidence) has the comparison with the separate calculations of the tests. |
