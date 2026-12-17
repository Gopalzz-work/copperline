# Separate circuit tests from system scenarios

## Status

Proposed

## Context

A circuit model and a system model cover different behaviours. Neither can prove a behaviour that its models omit.

## Decision

Use bounded external ngspice and OpenModelica runs for electrical measurements and system scenarios respectively. Bind stimuli, model revisions, units and measured limits to requirement IDs.

## Alternatives

Embed one simulator in the engine, require co-simulation for every case or treat a successful solver exit as a pass.

## Consequences

A missing model can permit a draft but cannot satisfy a mandatory check. Retain raw evidence and identify cases that require bench measurements.
