# Regression properties of the router comparison

The [rule](../regression-properties.md) applies to these rows. The [Node.js tests](../../../adapters/router-trial/test/trial.test.mjs) run with `.github/checks/router-trial.sh`.

| Source | Invariant and variation | Required check |
| --- | --- | --- |
| #69 review-1 name of an open net | An open net is found by the name that KiCad writes in its report. Reproduced with `SDI{slash}out0` of the demonstration board `tinytapeout-demo`: the open net was not seen. Vary the word in braces, and a name that is not on the board. | Node.js test of open nets |
| #69 review-1 new errors | Each error with other objects than before is new, also if the number is the same, and no type is left out. Reproduced with `solder_mask_bridge` and `starved_thermal`, which did not count. Vary the order of the objects and the number of equal errors. | Node.js test of new errors |
| #69 review-1 cut lists | A board is not complete if KiCad cut a list, before or after routing. Vary 198 and 199 errors, and 498 and 499 errors of the type `clearance` and open connections. | Node.js test of cut lists |
| #69 review-1 connected pads | The second router gets as many connections as `cp_ses_count` counts as missing. Reproduced with two overlapping pads of the demonstration board `RoyalBlue54L-Feather`: 140 connections, not 106. Vary a net that is connected, a net with three pads and a wrong list. | Node.js test of missing connections, and [`installed_router_trial`](../../../engine/tests/case_router_trial.cmake) |
| #69 review-1 hidden locked tracks | A locked track on a layer without routing is an obstacle for the second router. Reproduced with 13 tracks of the demonstration board `One-Air-Max`. | Node.js test of hidden layers |
| #69 review-1 refused session | A changed session is refused with `session_short`, not with any error. A board name without the prefix is refused. | [`installed_router_trial`](../../../engine/tests/case_router_trial.cmake) |
| #69 locked copper | Each locked track and via of a routed net is an obstacle that belongs to its net, and the input has no fixed track. Reproduced with the demonstration board `CM5_MINIMA_3`: with fixed tracks the router got no result. Vary tracks, vias and hidden layers. | Node.js test of locked copper |
