# Use KiCad's re-save as the reference for board files

## Status

Proposed

## Context

KiCad can change a file that it did not write itself. In a trial on KiCad 10.0.8, one demo board was unchanged after a re-save. In another, KiCad rewrote two dimension labels and the next save was identical.

## Decision

Re-save a copy of the original with the selected KiCad build. Compare Copperline's output against that copy. KiCad must not change the objects that Copperline wrote. Bytes outside the declared edit must not change in the user's file.

## Alternatives

Compare only against the original bytes, or accept any file that KiCad can open.

## Consequences

Each qualified build needs its own re-save evidence. Use a copy for every re-save. Never upgrade the user's board in place.
