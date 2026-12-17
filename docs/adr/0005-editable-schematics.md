# Treat human edits as constraints on schematic layout

## Status

Proposed

## Context

A person must be able to trace signals and change the circuit in stock KiCad. A complete redraw can erase unrelated work.

## Decision

Use native objects, visible overview paths, aligned channels and a netlist-derived pin index. Preserve human geometry and compare the approved baseline, current files and new intent before applying a scoped change.

## Alternatives

Flatten the drawing, regenerate every sheet from source or let the agent place individual objects without layout constraints.

## Consequences

Reject unresolved conflicts rather than guessing. Check identities, connectivity and ERC findings after re-save. The approved style does not establish that the experimental layouts handle arbitrary projects.
