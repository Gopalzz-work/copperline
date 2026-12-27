# Comparison of two routers

## Added

- Added a developer tool that compares the tscircuit autorouter with Freerouting on the same boards. The result: Copperline keeps Freerouting. The engine does not contain the tool. [Issue #69](https://github.com/Gopalzz-work/copperline/issues/69).
- Added `cp_ses_complete`. It is the one rule for a complete route, for the engine and the comparison. A count, a refusal or a check that was cut short is never complete. The outcomes of the engine do not change.

## Manual C review

This review is for `router_trial.c`, `router_trial_board.c` and `router_trial_kicad.c`. They are a test program, not a part of the engine. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Control flow and size | No `goto` or recursion. |
| Fixed bounds | Each loop stops at a constant or at a count from the job, the board or the session. A larger number is refused. |
| Memory | No `malloc`. All arrays are static. A file that does not fit is refused. |
| Input | The arguments and files come from the developer. The board and the session go through the readers of the engine, which have fuzz modes. |
| Evidence | `installed_router_trial` and `.github/checks/router-trial.sh`. |

## Documents

| Question | Read |
| --- | --- |
| Which router is better, and how was it tested? | [Comparison of two routers](../router-trial.md) |
