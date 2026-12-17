# Qualify KiCad releases before project upgrades

## Status

Proposed

## Context

A new installation can change the CLI, library contents or file formats independently. A successful version check does not prove a safe conversion.

## Decision

Require KiCad and its official libraries. Centralize build compatibility, format identifiers and CLI operations in a versioned adapter. Preview migrations on separate copies and require explicit adoption.

## Alternatives

Select the newest installation automatically, edit version constants across the engine or upgrade files in place.

## Consequences

Retain the original revision and toolchain selection. Unrecognized formats remain read-only. The prototype checks a disposable fixture and currently qualifies only KiCad 10.0.8.
