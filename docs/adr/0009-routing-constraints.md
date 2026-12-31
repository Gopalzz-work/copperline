# Separate routing preferences from mandatory limits

## Status

Proposed

## Context

KiCad net-class widths and via sizes are defaults. A narrower track does not necessarily trigger a rule violation.

## Decision

Derive constraints in the schematic phase. Keep fabrication capabilities, price preferences and engineering limits distinct. Emit enforceable rules where supported and identify other required checks.

In Phase 2, extend these limits to layout obligations: measurable statements about the finished board, each with a limit, a source and a checker. Take default limits only from a reviewed layout profile that an engineer adopts for the project. See the [Phase 2 specification](../specs/2026-12-22-phase-2-pcb.md#2-derive-the-layout-obligations).

## Alternatives

Set only net-class defaults or defer all constraints until routing.

## Consequences

The handoff must include assumptions and sources. Recheck actual geometry in Phase 2. A changed stackup can invalidate calculations without changing the schematic.
