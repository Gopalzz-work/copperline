# Freerouting adapter

## Added

- Added the part of the Freerouting 2.6.0 adapter that does not need other board tickets: it writes the design file, runs the router in a separate process and checks the session that comes back. No command uses it yet. [Issue #68](https://github.com/Gopalzz-work/copperline/issues/68).
- Added the routing job from a KiCad board and the net classes of its project. The job names each net that stays with KiCad. [Issue #68](https://github.com/Gopalzz-work/copperline/issues/68).
- Added a stop request for the router, and time limits up to 30 minutes. The router has a private directory for its temporary files. [Issue #68](https://github.com/Gopalzz-work/copperline/issues/68).
- Added the fuzz modes `router-session`, `router-result`, `router-board` and `router-project`.

## Changed

- A drawing that touches copper of a net, or the hole of a pad or via on a layer without its copper, has the clearance of that net in the job. Before, it had the clearance of the class `Default`, and KiCad reported a clearance error for a track beside it.
- A curve and a filled rectangle with round corners are wider in the job by the error of the lines that KiCad draws for them (`max_error`). An arc with equal ends is a complete circle, as in KiCad.
- Copper of one net is connected when it overlaps, as in KiCad. Before, the end of a track had to be in the other copper.
- For a job from a KiCad board, Copperline does not use a track or via of the router that leaves the board, and counts it. Such a result is never complete. `drop_outside = false` refuses the complete session, as before.
- Copperline does not use a track that Freerouting draws in the zone of its own net on a power layer, and counts it. Before, Freerouting could stop with an error on a board with such a zone.
- Freerouting starts again with the memory limit for child processes. Without this change, Java and the native Linux program could not reserve their memory.
- The router gets an area without vias for each round hole that stays, so new vias have the distance `min_hole_to_hole` from it.
- A net with a tuning profile stays with KiCad.
- The check refuses a new track of a different net on the unused copper of a pad. Its work limit counts all searches, and it is lower.
- A pad or area can have a clearance of its own, and a pad can say that zones do not connect it.
- The check finds unused copper that KiCad brings back because of the route. A contact with a different net is refused. A distance that is too small is counted in `near_rings`.
- The check assumes that unused copper of a pad or via is possibly there, before and after the route. It is absent only when no copper that can connect is near. It is certain only with the exact rule of KiCad, and only then a session or board is refused. Before, the check could call a route complete when KiCad found a short circuit.
- `near_rings` counts the places that the route can have changed. The new field `old_rings` counts the places where it changed nothing, and it does not prevent a complete result.
- A rule area without vias or without pads is compared with copper that comes back.
- A net with a pad without plating on two or more layers stays with KiCad, because such a pad does not connect its layers. The same applies to a net with an arc whose contacts KiCad possibly does not see.
- Only the connections that KiCad sees with certainty are counted. KiCad 10.0.9 does not see each contact of an arc, of a pad with a circle in its outline, or in the tolerance. So a result can be partial where an arc ends in a rectangular pad.
- New vias with holes that are too near to another via, or to the hole of a pad, are counted in `near_vias`. A result with `near_vias` or `near_rings` is never complete. `distances_open` says that KiCad must check the other distances.
- `refill_zones` in the result says that new copper is in or near a zone of a different net, so KiCad must fill the zones again.
- A board that already has a short circuit is refused with `board_short` before the router starts, also when only unlocked tracks cause it. The maintainer decided this on 2026-12-27.
- A board that needs too much work for the check is refused before the router starts. The check needs less work for boards with many tracks.
- A small board with curves, circles or arcs in custom pads is accepted. Before, 8 such pads could need more than the work limit.
- `custom_rules` in the result says if the project has custom rules (`.kicad_dru`). Copperline and the router do not use them. `cp_dsn_rules_custom` looks for them.
- The documentation says that the zones must be filled again before each DRC, also when `refill_zones` is false.
- The proxy settings and the place of the result file are arguments of the router, so no environment variable changes them. A child process can have 16 arguments.
- An oval hole with two equal sizes is a round hole, as in KiCad. A drill that is wider than 1 metre gives `limit_exceeded`.

## Manual C review

This review is for the 18 sources in `engine/parts/freerouting.cmake`. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Control flow and size | No `goto` or recursion. Each function has at most 60 lines, and the clang-tidy policy passes. |
| Fixed bounds | Each loop stops at a number from the job, the session or a constant. The job check refuses more than `CP_DSN_MAX_RECORDS` records and more than `CP_DSN_MAX_SHAPE_POINTS` points in a shape. The loop over the parts of a track stops when a step moves nothing. Each step goes to a different track end, pad or via, so their number is the limit. |
| Memory | No `malloc`. The caller supplies all arrays with their sizes. The job from a board counts its records in a first pass and writes them in a second pass. The two counts must be equal. A table with the members of locked groups is in the same memory. A small array gives `limit_exceeded` or `session_limit`. A command must put arrays above 16 MiB in the shared command storage. The largest frame is 9,872 bytes of stack and the longest path from these sources is 15,592 bytes (GCC 13.3, `-O3`, `stack-use.sh`). The limits are 16,384 and 32,768. |
| Integers and `double` | Coordinates are whole nanometres. Differences are calculated as `int64_t` or `double`. Distances use `double`, which has every whole nanometre in the permitted range. The job from a board also uses `sin`, `cos`, `atan2`, `ceil`, `floor`, `sqrt` and `fabs` for arcs and angles, and the result becomes whole nanometres. |
| Text of the board and project | The board text comes from the board reader and its index. The project file goes through the JSON reader with its limits. Both have a fuzz mode. A net class pattern becomes a list of at most 1,032 states, so the time is at most the number of states for each character of a name. The work of all nets and patterns, of the outline, of the search for pad positions, and of the comparison of tracks with areas has one limit (`CP_DSN_STEPS`). |
| Text from the router | The session and the result file are untrusted. Both readers have a length, a limit for the depth and a fuzz mode, and they refuse each item that they do not know in the used parts. |
| Process | The arguments go to the program without a shell. The environment and the end of child processes have [known gaps](../freerouting.md#the-router-process). |
| Assertions (rule 5) | No `assert`. Each check stays active in a release build and gives an error with a reason. |
| Evidence | `unit_ses`, `unit_ses_changes`, `unit_dsn_changes`, `unit_freerouting`, `unit_dsn_board`, `unit_dsn_board_limit`, `unit_dsn_rules`, and the runs in [Test with the real router](../freerouting.md#test-with-the-real-router). |

## Documents

| Question | Read |
| --- | --- |
| What does the router get, and what does the check refuse? | [Routing with Freerouting](../freerouting.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/freerouting.md) |
