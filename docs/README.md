# Copperline design documents

Copperline is a proposed Python-free KiCad engine for AI agents. The first deliverable is a schematic that an engineer can inspect and edit in KiCad. The second is a PCB and a verified manufacturing package. The documents describe the target, not shipped software.

**Prerequisite:** A supported KiCad installation (initial target: KiCad 10) with `kicad-cli` and the official symbol and footprint libraries. Copperline [uses stock symbols first](specs/2026-12-17-copperline.md#symbol-selection-and-creation) and creates missing symbols in the project library.

## Start here

| Question | Read |
| --- | --- |
| How do I change KiCad versions without risking a project? | [Upgrade workflow](specs/2026-12-17-copperline.md#changing-kicad-versions) and [release checks](architecture.md#kicad-compatibility) |
| What must Copperline deliver? | [Product specification and acceptance tests](specs/2026-12-17-copperline.md) |
| How should a person trace or change a circuit? | [Schematic review and editing](specs/schematic-editing.md) |
| Where do the C11 engine and external tools meet? | [Architecture](architecture.md) |
| How fast should interactive changes be? | [Proposed performance budgets](architecture.md#performance-acceptance) |
| What must pass before merge? | [GitHub-hosted checks](architecture.md#verification-on-github-hosted-runners) |
| What do the project terms mean? | [Glossary](../GLOSSARY.md) |

## Decisions and research

- [ADR 0001](adr/0001-c11-engine.md) explains why both phases share one C11 engine.
- [Professional checks](research/professional-checks.md) gives primary sources, a worked power supply example and the proposed tscircuit trial.
- [KiCad kit comparison](research/kicad-kit.md) identifies reusable behaviours, failure cases and differences from the existing kit.

The specification defines required behaviour. The architecture defines how to achieve it. Research notes are supporting evidence. The TSX evaluation, library selection and performance measurements are still open.

## History

The [original specification](history/2026-12-16-spec.md) and [original architecture](history/2026-12-16-architecture.md) preserve earlier research. They do not define the current language, phase order or approval policy.
