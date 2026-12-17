# Keep one portable C11 engine behind both design phases

## Status

Proposed

## Context

Copperline needs fast, predictable local checks and editable KiCad files even when an agent or supplier is unavailable.

## Decision

Use one ISO C11 core for schematic and board design, with OS adapters and separate processes for external tools. This replaces the proposed Rust implementation and makes resource limits, ownership and error recovery explicit responsibilities of the project.

## Alternatives

The earlier proposal used Rust. Separate implementations for each phase would also require two ways to represent and verify design intent.

## Consequences

The schematic phase must stand alone. The board phase consumes a human-approved revision rather than regenerating the circuit from prose. The [tscircuit trial](../research/professional-checks.md#candidate-schematic-input-tscircuit) can change how an agent supplies connectivity without changing that contract.
