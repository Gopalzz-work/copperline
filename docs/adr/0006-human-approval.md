# Bind human decisions to a verified revision

## Status

Proposed

## Context

A successful command does not establish an electrical pass. An earlier approval may refer to obsolete inputs.

## Decision

Bind schematic, prototype and production approvals to specific manifests. Reserve approval and scoped waivers for a human engineer. Distinguish missing evidence from both failure and success.

## Alternatives

Allow agent sign-off, infer approval from tool exit codes or copy decisions to a changed revision.

## Consequences

Reopen affected decisions after a relevant change. Preserve the original evidence and rationale. Restoring files does not restore authority. Production approval requires physical evidence.
