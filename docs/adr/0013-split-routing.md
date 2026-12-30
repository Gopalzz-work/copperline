# Route sensitive nets natively and ordinary nets externally

## Status

Proposed

## Context

Freerouting is maintained, runs headless and uses GPL-3.0. Its 2.6.0 release recognises differential pairs but does not yet tune pairs or lengths. A complete native autorouter would repeat work that already exists.

## Decision

Route fan-out, power, thermal, impedance-controlled and matched nets in the C11 engine. Send the remaining nets to a pinned Freerouting process through a DSN and SES adapter. Validate every returned session before merging it.

## Alternatives

Write a general autorouter, or send every net to an external router.

## Consequences

The native router is the largest implementation risk in Phase 2. The adapter must write DSN and read SES because `kicad-cli` 10.0.8 does neither. A second router can replace Freerouting only after a trial on the same boards.

That trial is done for the tscircuit autorouter 0.0.1190 ([issue #69](https://github.com/Gopalzz-work/copperline/issues/69)). It completed 10 of 22 boards and Freerouting 12, so Freerouting stays. As measured, before two faults of the converter were corrected, it completed 7. Without the rule for the track width of the net class it would complete 11. No board was complete only with the tscircuit autorouter. See [Comparison of two routers](../router-trial.md).
