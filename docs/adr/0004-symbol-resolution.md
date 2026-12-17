# Reuse verified official symbols before generating a fallback

## Status

Proposed

## Context

An identical part name does not guarantee a correct package, pinout or unit mapping. Regeneration can also overwrite reviewed local changes.

## Decision

Search installed official KiCad symbols first. Generate a native project-local definition only after a complete search finds no compatible symbol and manufacturer evidence resolves the pins.

## Alternatives

Generate every symbol, accept a name match alone or write new definitions into global libraries.

## Consequences

Check both paths against the same pin and pad evidence. Preserve reviewed selections and package local libraries with the design. An unavailable library is not a confirmed miss.
