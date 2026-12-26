# Copperline design documents

Copperline is a Python-free KiCad engine for AI agents. The first deliverable is a schematic that an engineer can inspect and edit in KiCad. The second is a PCB and a verified manufacturing package. The specifications and the architecture describe the target. [The release notes](release-notes-1.0.0.md) describe version 1.0.0 of the schematic program.

**Prerequisite:** A supported KiCad installation (initial target: KiCad 10) with `kicad-cli` and the official symbol and footprint libraries. Copperline [uses stock symbols first](specs/2026-12-17-copperline.md#symbol-selection-and-creation) and creates missing symbols in the project library.

## Start here

| Question | Read |
| --- | --- |
| How do I inspect a KiCad project and read the result? | [Inspection CLI](inspect-cli.md) |
| How do I copy or edit a KiCad project without losing bytes? | [Round-trip CLI](roundtrip-cli.md) |
| How do I change a KiCad project in place, and keep the edits of a person? | [Preview and apply a change](edits.md) |
| How do I define, question and check engineering requirements? | [Requirements validation](requirements.md) |
| Can I write a circuit in TSX? | [Optional tscircuit adapter](tscircuit-adapter.md) |
| How do I check a part, its pins and its footprint against the installed libraries? | [Part evidence](part-evidence.md) |
| How do I compare a build with saved stock data? | [Stock check](stock-check.md) |
| How do I use a reviewed reference circuit and check its instances? | [Reference circuits](reference-circuits.md) |
| How do I generate an editable KiCad project from a circuit and part records? | [Schematic generation](schematic-generation.md) |
| How do I select the layout of a sheet, and what does Copperline refuse? | [Schematic layout](schematic-layout.md) |
| How do I give an existing sheet a new layout without a change of its connections? | [Layout change](relayout-cli.md) |
| How do I draw an overview with blocks and traceable paths? | [Schematic overview](schematic-overview.md) |
| How do I check rail budgets, logic levels, connectors and power sequences? | [Rail check](rail-check.md) |
| How do I check a schematic with KiCad, or compare a project with its upgrade? | [Schematic check and upgrade check](schematic-check.md) |
| How do I calculate net classes, track widths and clearances and put them in KiCad? | [PCB constraints](pcb-constraints.md) |
| How do I check rail sequences and load steps with a system model? | [System simulation](system-simulation.md) |
| How do I test a circuit against its requirements with ngspice? | [Circuit simulation](circuit-simulation.md) |
| How do I examine the effect of component variation on a circuit? | [Variation study](variation-study.md) |
| How do I check derating, tolerances and the effects of faults? | [Stress check](stress-check.md) |
| How do I find the pins of a net, or see the result of one edit, without a start of KiCad? | [Fast lookups and previews](native-previews.md) |
| How fast are they, and how is this measured? | [Benchmark](benchmark.md) |
| How do I make drawings for a review, and what does Copperline find in them? | [Review drawings](review-drawings.md) |
| How does an AI agent use Copperline through MCP? | [MCP server](mcp-server.md) |
| What do the checks prove, and how does a person approve a design? | [Review a design and record decisions](review.md) |
| How do I give a complete design to a person or to the board phase? | [Package a design](package.md) and [the review of the first release](release-review.md) |
| How do I recover an interrupted change, or undo a finished one? | [Transactions](transactions.md) |
| How do I use datasheets.md for part evidence? | [Part evidence from datasheets.md](datasheets-md.md) |
| How do I change KiCad versions without risking a project? | [Upgrade a project](upgrade.md), [upgrade check](schematic-check.md#upgrade-a-project), [upgrade workflow](specs/2026-12-17-copperline.md#changing-kicad-versions) and [release checks](architecture.md#kicad-compatibility) |
| What does version 1.0.0 do, and how do I install it? | [Release notes](release-notes-1.0.0.md) |
| Which exceptions must the maintainer accept or question for version 1.0.0? | [Exceptions](release-exceptions-1.0.0.md) |
| What runs today? | [Local verifier](../README.md#run-the-local-checks), [separate prototype](architecture.md#what-runs-on-the-prototype-branch) and [handoff](HANDOFF.md) |
| What does the board (PCB) work change, and where are its documents? | [Changes of each part](changes/) |
| How do I register board sources, tests and commands? | [Board parts](agents/board-parts.md) |
| How does `/implement-spec` select agents? | [Implementation and independent review](specs/2026-12-17-copperline.md#implementation-and-independent-review) and [ticket workflow](../.agents/skills/copperline-spec/SKILL.md) |
| What must Copperline deliver? | [Product specification and acceptance tests](specs/2026-12-17-copperline.md) |
| How will Copperline place, route and check a board? | [Phase 2 specification](specs/2026-12-22-phase-2-pcb.md) |
| How should a person trace or change a circuit? | [Schematic review and editing](specs/schematic-editing.md) |
| Where do the C11 engine and external tools meet? | [Architecture](architecture.md) |
| How fast should interactive changes be? | [Proposed performance budgets](architecture.md#performance-acceptance) |
| How does a verified dependency release another ticket? | [Integration progress](../.agents/skills/copperline-spec/progress.md) |
| How do we prevent repeat defects? | [CI regression properties](agents/regression-properties.md) |
| How is the owned C11 code manually reviewed? | [Manual Power of Ten, CERT C and MISRA-informed review](manual-review-c11.md) |
| What protects main and scopes diagnostics? | [Guardrails](specs/2026-12-17-integration-guardrails.md) and [plan](plans/2026-12-17-integration-guardrails.md) |
| What must pass before merge? | [Local and hosted profiles](specs/2026-12-17-verification-profile.md), [implementation plan](plans/2026-12-17-verification-profile.md) and [GitHub-hosted checks](architecture.md#verification-on-github-hosted-runners) |
| What do the project terms mean? | [Glossary](../GLOSSARY.md) |

## Decisions and research

- [ADR 0001](adr/0001-c11-engine.md) explains why both phases share one C11 engine.
- Inputs and compatibility: [agent and design intent](adr/0002-agent-and-design-intent.md), [KiCad profiles](adr/0003-kicad-compatibility.md) and [symbol selection](adr/0004-symbol-resolution.md).
- Design review: [editable schematics](adr/0005-editable-schematics.md), [human approval](adr/0006-human-approval.md) and [offline part evidence](adr/0007-offline-parts.md).
- Verification: [simulation](adr/0008-simulation-evidence.md), [routing constraints](adr/0009-routing-constraints.md), [C11 checks](adr/0010-critical-c11-checks.md) and [incremental previews](adr/0011-incremental-preview.md).
- Board design: [KiCad re-save reference](adr/0012-kicad-resave-reference.md), [split routing](adr/0013-split-routing.md) and [external quality benchmark](adr/0014-external-quality-benchmark.md).
- [Professional checks](research/professional-checks.md) gives primary sources, a worked power supply example and the proposed tscircuit trial. The [trial results](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md#evidence-and-limitations) document what was tested.
- [KiCad kit comparison](research/kicad-kit.md) identifies reusable behaviours, failure cases and differences from the existing kit.

The specification defines required behaviour. The architecture defines how to achieve it. Research notes are supporting evidence. The [TSX evaluation](tscircuit-adapter.md#recommendation) recommends an optional adapter and needs a human decision. Library selection and performance measurements are still open.

## History

The [original specification](history/2026-12-16-spec.md) and [original architecture](history/2026-12-16-architecture.md) preserve earlier research. They do not define the current language, phase order or approval policy.
