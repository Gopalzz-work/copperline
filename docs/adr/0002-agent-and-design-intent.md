# Separate agent interpretation from design intent

## Status

Proposed

## Context

An agent can interpret a design brief, but the engine must reproduce checks without a model or network. Repeated TSX blocks can share local references.

## Decision

Let the agent supply structured requirements and connectivity separately. Normalize one graph using instance paths, physical components and pin numbers. Evaluate tscircuit as an optional external builder, not as the engine model.

## Alternatives

Interpret prose inside the core, adopt TSX as the internal model or maintain a second hand-written netlist.

## Consequences

Keep executable inputs isolated and accept prebuilt data offline. Reject ambiguous pin maps. The dual-device trial needed an explicit mapping between physical pins and KiCad units.
