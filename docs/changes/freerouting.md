# Freerouting adapter

## Added

- Added the part of the Freerouting 2.6.0 adapter that does not need other board tickets: it writes the design file, runs the router in a separate process and checks the session that comes back. No command uses it yet. [Issue #68](https://github.com/Gopalzz-work/copperline/issues/68).
- Added the fuzz modes `router-session` and `router-result`.

## Manual C review

This review is for the seven sources in `engine/parts/freerouting.cmake`. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Control flow and size | No `goto` or recursion. Each function has at most 60 lines, and the clang-tidy policy passes. |
| Fixed bounds | Each loop stops at a number from the job, the session or a constant. The job check refuses more than `CP_DSN_MAX_RECORDS` records and more than `CP_DSN_MAX_SHAPE_POINTS` points in a shape. The loop over the parts of a track stops when a step moves nothing. Each step goes to a different track end, pad or via, so their number is the limit. |
| Memory | No `malloc`. The caller supplies all arrays with their sizes. A small array gives `limit_exceeded` or `session_limit`. A command must put arrays above 16 MiB in the shared command storage. |
| Integers and `double` | Coordinates are whole nanometres. Differences are calculated as `int64_t` or `double`. Distances use `double`, which has every whole nanometre in the permitted range. The only function of the math library is `sqrt`, for the direction of an oval pad. |
| Text from the router | The session and the result file are untrusted. Both readers have a length, a limit for the depth and a fuzz mode, and they refuse each item that they do not know in the used parts. |
| Process | The arguments go to the program without a shell. The environment, the temporary directory and the end of child processes have [known gaps](../freerouting.md#the-router-process). |
| Assertions (rule 5) | No `assert`. Each check stays active in a release build and gives an error with a reason. |
| Evidence | `unit_ses`, `unit_ses_changes`, `unit_freerouting`, and the runs in [Test with the real router](../freerouting.md#test-with-the-real-router). |

## Documents

| Question | Read |
| --- | --- |
| What does the router get, and what does the check refuse? | [Routing with Freerouting](../freerouting.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/freerouting.md) |
