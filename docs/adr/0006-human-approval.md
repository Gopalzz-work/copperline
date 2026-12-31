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

The proof of a person is an SSH signature with a key that has a password. The list of trusted keys needs administrator rights. The alternatives were a typed confirmation, which an agent with a terminal can also give, and an approval on GitHub, which needs a network and which an agent with the login of the person can also give.
