# Separate fast previews from verified results

## Status

Proposed

## Context

A small local edit should not wait for unrelated simulations, but stale results can conceal a changed requirement or net.

## Decision

Index the project, recompute affected dependencies and report pending work explicitly. Reuse only complete evidence with matching inputs, configuration, tools and library fingerprints.

## Alternatives

Recompute everything on every edit or trust timestamps and reuse partial results.

## Consequences

Compare incremental and full results. Measure end-to-end time separately from native preview latency. The proposed performance budgets have not been established by the small trials.
