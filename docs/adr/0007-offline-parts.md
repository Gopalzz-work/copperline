# Keep external part services optional

## Status

Proposed

## Context

Library lookups and availability checks can require private credentials. Supplier data also changes independently of the electrical design.

## Decision

Use reviewed local part records as engineering evidence. Offer datasheets.md through the agent and a separate optional JLCPCB sourcing check. Keep credentials outside design data and CI.

## Alternatives

Require a live supplier account, treat stock as electrical suitability or substitute parts automatically.

## Consequences

Offline checks can replay reviewed data. Missing or stale stock remains unknown. A substituted part must pass a new engineering review.
