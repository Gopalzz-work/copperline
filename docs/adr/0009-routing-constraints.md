# Separate routing preferences from mandatory limits

## Status

Proposed

## Context

KiCad net-class widths and via sizes are defaults. A narrower track does not necessarily trigger a rule violation.

## Decision

Derive constraints in the schematic phase. Keep fabrication capabilities, price preferences and engineering limits distinct. Emit enforceable rules where supported and identify other required checks.

## Alternatives

Set only net-class defaults or defer all constraints until routing.

## Consequences

The handoff must include assumptions and sources. Recheck actual geometry in Phase 2. A changed stackup can invalidate calculations without changing the schematic.
