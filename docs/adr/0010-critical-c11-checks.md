# Apply the Safety-critical policy to a desktop engine

## Status

Proposed

## Context

The host target and the level of static analysis are independent. Tools cannot establish complete coverage of critical programming rules.

## Decision

Keep Desktop as the target. Apply the Safety-critical analyzer policy to owned C11 code, review critical paths manually and run normal builds and functional tests locally. Require separate GitHub-hosted engineering checks and human review on the reviewed revision.

## Alternatives

Use the default desktop diagnostics alone, rely on private runners or infer compliance from an analyzer pass.

## Consequences

Keep third-party code separate. Report missing evidence explicitly. The [opt-in profile](../specs/2026-12-17-verification-profile.md) selects local tests without changing explicit full verification. Missing sanitizer runtimes on a developer PC do not waive the hosted requirement. The prototype workflow does not establish production readiness.
