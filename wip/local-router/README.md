# Unfinished: the board part of the local router (ticket T14, #66)

Do not merge this folder. No build, test or check uses it. The next commit removes it, so that the
pull request has only the finished part. To get it back: `git checkout <this commit> -- wip`.

## The files

| Path | What it is |
| --- | --- |
| `engine/src/route_board.*`, `route_board_inner.h` | Part 2: makes the scene of the router from a KiCad board, its rules and its drills. |
| `engine/src/route_board_net.c` | Part 2: the ends and the existing tracks of one net. |
| `engine/src/route_board_mask.c` | Part 2: openings of the solder mask, so that no track goes through the opening of another net. |
| `engine/src/route_board_object.c` | Part 2: names of the objects in the way, and the new copper as board edits (`CpBoardOp`). |
| `engine/src/route_board_move.*` | Part 3: moves the tracks that the router owns, and takes a move back if it does not help. |
| `engine/tests/test_route_board.c` | Tests of parts 2 and 3. |
| `tools/` | Test programs. They have no review. |

## What it needs

`dsn_board.h` and `dsn_rules.h` of ticket T16 (#68). They are on `claude/project-thread-vl7lbs` and
not in `integration/phase-2` yet.

## Build and test

```sh
git merge --no-commit origin/claude/project-thread-vl7lbs
cmake -S . -B build/wip -G Ninja -DCOPPERLINE_REAL_KICAD_TESTS=OFF
cmake --build build/wip --target copperline_core
wip/local-router/tools/build.sh build/wip
```

State on 2026-12-23 with commit b6e83ec8 of that branch: two tests fail and all others pass.

- `move: five nets, one after the other`. This is a real fault: with four or more nets, one net has no
  way and the moves are taken back. The cause is not known.
- `names: a circle, and a text without a record`. It passed with an older version of T16. The last
  area of the job is now at the via and not at the text, so probably only the test is out of date.

There is also one `-Wconversion` warning, in `mark_movable` of `route_board_move.c`.

## Not done

- Tests that find these faults from `tools/faults_board.json`: `object net`, `object best`,
  `object wire net`, `names twice`, `move rounds`, `move movable fixed`, `move steps`.
- `CP_DSN_NET_TUNED` is a new state of a net in T16 (a net class with a tuning profile). The router
  refuses such a net as it refuses each net that is not `CP_DSN_NET_ROUTED`. No test covers it.
- Registration in `engine/parts/route.cmake`, documents, regression rows, coverage, clang-tidy, stack
  check, a case with real KiCad, and a review.

## The tools

All programs link `libcopperline_core.a` of a normal build. Example:

```sh
gcc -std=gnu11 -O2 -w -Iengine/src -Iengine/tests -Iwip/local-router/tools/review -o /tmp/fuzz \
    wip/local-router/tools/review/fuzz.c engine/tests/route_testing.c \
    build/wip/libcopperline_core.a -lm
/tmp/fuzz 1 3000
```

| Tool | Use |
| --- | --- |
| `faults.py` with `faults_search.json`, `faults_board.json` | Puts one deliberate fault at a time into the code and shows the faults that no test finds. |
| `review/fuzz.c FIRST LAST` | The reviewer's random boards. `unsafe`, `conn`, `corner`, `check_failed`, `contra` and `blockers_bad` must be 0. |
| `review/ref.c FIRST LAST` | Compares "no way" with a separate search on a fine grid. `wrong` must be 0. |
| `review/t1.c` to `t16.c`, `ext.c`, `many.c`, `zone.c`, `hash.c` | Single scenes of the reviewer. |
| `pairs.c FIRST LAST` | Large boards: after a partial result, no two open groups may have a way. |
| `lens.c` | Lengths of 400 random boards, to compare two versions. |
| `rb.c`, `each.c` | Route the nets of a real board again (need `route_board*`). |
| `drc.py` | Runs `rb` and shows the violations that KiCad finds only after the routing. |
| `syn.py PITCH OUT CELLS` | Makes a dense test board with a project file. |
