# Measure engineering quality on an external benchmark

## Status

Proposed

## Context

A board can pass DRC and still be a poor design. In the DeepPCB preprint, 97% of attempts were connected and DRC-clean, but 31% met every engineering criterion.

## Decision

Measure DeepPCB and private tasks in [Phase 3](https://github.com/Gopalzz-work/copperline/issues/120), after version 1.0. Release 2.0 does not wait for the result and makes no quality claim from it. Grade DeepPCB with its own reviewer, not Copperline's checks. Claude judges the private tasks blind against professional boards, after it passes a test with planted faults. Record a baseline of the same models without Copperline.

## Alternatives

Rely on DRC results, or grade boards only with Copperline's own checks.

## Consequences

Benchmark runs cost money and need a budget. Keep task answers and thresholds out of the engine, the layout profile and the agent guide. Runs are internal tests: keep the results and boards out of the public repository and make no ranking claim from them. An AI judge can share the blind spots of the AI that made the board, so do not describe its result as an engineer's review.
