# Measure engineering quality on an external benchmark

## Status

Proposed

## Context

A board can pass DRC and still be a poor design. In the DeepPCB preprint, 97% of attempts were connected and DRC-clean, but 31% met every engineering criterion.

## Decision

Gate the Phase 2 release on DeepPCB and on private tasks graded by an engineer. Use the benchmark's reviewer, not Copperline's own checks. Record a baseline of the same models without Copperline.

## Alternatives

Rely on DRC results, or grade boards only with Copperline's own checks.

## Consequences

Benchmark runs cost money and need a budget. Keep task answers and thresholds out of the engine, the layout profile and the agent guide. State the benchmark and date with any quality claim.
