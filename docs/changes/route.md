# Local router

## Added

- Added the search and the clearance check of the local router. It connects the copper of one net with tracks at multiples of 45 degrees and vias, keeps the clearance to all copper, holes, edges and areas, and never uses a smaller width than the rule. When a net cannot be routed, the result has the best part, the objects in the way and the reason. In case of doubt, no answer is a success: a check that measured nothing is `CP_ROUTE_FAULT_NOT_CHECKED`, a reason says that there is no way only after a complete search, and a list of objects is known only after a second run without them. No command uses it yet. [Issue #66](https://github.com/Gopalzz-work/copperline/issues/66).
- Added the local router on KiCad boards. It reads the board, routes one net after the other, checks all new copper together with the board, and makes the edits. A net is complete only after this check, and only when no zone makes a connection, no unused copper comes back without space, no holes are too near, no copper of the net touched other copper before the route, and the project has no custom rules. In each other case, the answer is "open" or "not checked". Copper that touches copper of a net has the clearance of that net, as in KiCad. The same applies to copper on the hole of a pad or via whose own copper KiCad removed on this layer. A board with a short circuit is refused before the route. A new via in a pad and a track below the width of the net class need an option.
- The hole of a new via keeps its distance to drawings and texts, the clearance of a pad or footprint is never lost, and the hole of a blind or buried via is only on its layers. Shapes on the layer `Margin` are an edge. Curves, round corners and arcs have a margin for the lines that KiCad draws for them, also with a large `max_error` in the project. The [table of all pairs](../local-router.md#the-distance-to-each-object) has the rule for each case.
- Added a limit of the work for one call of the local router. It is a fixed number of steps, so the result does not depend on the computer.
- Added `cp_ses_check_permitted`, which accepts a smaller width for the nets that the caller names. `cp_ses_check` and the Freerouting route stay strict.
- Added the move of own tracks. The router writes `<board>.routes.json` beside the board, with its tracks and requests, in the same transaction as the board. In a later call, it can remove these tracks to make a way for a new net, and routes their nets again. A track that a person changed, locked, grouped or copied is not own. A change stays only when no net is worse. A net with own copper at one of its zones stays in its place. The result names the nets with a zone that can lose copper, and no such net is complete. It also names the limit that stopped a change. [Own tracks](../local-router.md#own-tracks) has the rules.
- `cp_board_save_preview` accepts one record beside the board, which changes in the same transaction. The report of the preview names it. The rules check of a schematic ignores `<board>.routes.json`.

## Documents

| Question | Read |
| --- | --- |
| How does the local router work, and what can it not do? | [Local router](../local-router.md) |
| How do I use it in C? | The comments in `engine/src/route_board.h` for a KiCad board, and in `engine/src/route.h` for a scene of shapes |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/route.md) |

## Manual C review

This review is for `route.c`, `route_*.c` and their headers, and for the changes in `dsn_*.c` and `ses_check.c` for the local router. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Memory | No allocation. The caller supplies the memory, and `cp_route_reserve` gives parts of it after a check of the size and with the alignment of each type. When it is too small, the search takes a coarser grid or ends with a reason. There is no static data that can change. `route_board.c` counts all items before it reserves them. When an array is full, `full` is set, and no function uses such a scene. |
| Limits before work | `cp_route_input` checks all counts, sizes, layers, groups and points first. `unit_route_sizes` shows that a refused input does not change the memory. |
| Recursion and loops | No function calls itself, and there are no function pointers. The number of steps of a search is limited to four times the number of states. The proof that a place is closed visits each point of its grid one time. The attempts of one connection, the changes for vias that are too near and the connections of one net have constant limits. The proof for the list of objects runs the connections again, at most four times. It is not a recursion: the second run does not explain its result. All these loops also share one limit of the work (`cp_route_spend`). After it, no search says that there is no way. `join_all` of `route_board_net.c` compares each pair of at most 8,192 pieces of the net, and counts the sides of both shapes in the limit of the work. At the limit it stops, and a missing way is then no proof. `first_of` of `route_board_contact.c` ends, because each item points to an earlier item or to itself. |
| Stack | The deepest path is far below the limits (GCC 13.3.0, `-O3`, `stack-use.sh`). |
| Integer safety | Coordinates are at most 1 m, and each point is checked before use. Differences and products use 64 bits. The costs of a search use 24 bits, and a cost above this limit stops the search with a reason. |
| Floating point | `double` gives distances and the marks on the grid. The search accepts a distance that is at most 0.01 nm too small, because that is within the error of the calculation. The last decision about each clearance is in `cp_geom_distance`. The tracks of 40 random boards are equal with GCC and Clang, on x64 and on emulated ARM64, with and without joined multiply and add instructions (version of 2026-12-23), and with GCC, Clang and MSVC on x64 (this version). |
| Default answer | `CpRouteBoardAnswer` starts with `CP_ROUTE_NOT_CHECKED`. Only `cp_route_board_check` sets `checked`, as its last step, and each change of the new copper clears it. `cp_route_board_answer` and `cp_route_board_edits` look at it first. The state `CP_ROUTE_NET_COMPLETE` is at one place in the code, after each doubt. |
| Own tracks | The state of a record starts with "not read", and only a complete read sets it to "good". `route_own.c` starts with "not own" for each object. A plan has edits only after the last check, which compares all nets with the board before the call. In `route_move_zone.c`, copper counts as copper at the zone when the distance cannot be measured, when the limit of the comparison is reached, or when a value of the margin cannot be read. |
| Indices | The numbers of points, states, layers, ends and items come from counts that the input check limits. CP_BOARD_NONE marks a missing one, and each use checks it. |
| Output | The arrays of the caller have a capacity, and the router checks it before each write. A route that the second calculation refuses is removed from the result. |
| Suppressions | Only `bugprone-easily-swappable-parameters`, for small functions with two numbers of one type. The tests find an exchange. |
| Exceptions | Power of Ten rule 5 (assertions): the code has none. The checks of the input and `cp_route_check` take their place. |
| Evidence | The `unit_route` cases, `installed_route_save`, ASan and UBSan runs, clang-tidy and Cppcheck. [Evidence](../local-router.md#evidence) has the comparison with the separate calculations of the tests. |
