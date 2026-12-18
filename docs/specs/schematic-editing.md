# Schematic review and editing

A person must be able to understand, change and verify a Copperline schematic in stock KiCad without the AI agent, TSX toolchain or network. A review PDF complements the native schematic. It cannot replace it.

## Approved Phase 1 layout style

Use the approved overview and A4 detail sheets as the visual reference for new drawings. Apply the same style to an existing sheet only within the requested edit scope. Approval of the style does not approve a circuit, a fabrication package or the prototype algorithms.

- **Overview.** Order the main blocks by signal flow. Align adjacent ports and draw continuous wires where possible. Route longer feedback paths in separate lanes below the blocks. Include a controller pin index.
- **Detail sheets.** Put the functional title and sheet path at the top. Keep the circuit in the main area, the pin and net index on the right, and engineering notes below. Leave the title block clear.
- **Component groups.** Align equivalent channels. Keep the symbol body and pin spacing fixed. Adjust the wire lengths to make room for references, values and edits. Group test points in a labeled row when that makes them easier to find.
- **Review copy.** Derive the pin index from the KiCad netlist for that revision. Mark open pins and parts not fitted. Show existing ERC errors separately from new findings. Never infer a junction from a visual crossing.

If the content does not fit, report a layout conflict. Do not shrink text, move locked items or change electrical connections to make it fit.

The local reference trials are `93fc757` (overview) and `e933a36` (component layout). They covered two overviews and ten A4 detail sheets. The two A3 carrier sheets were unchanged. The trials did not establish general placement quality or faster human review.

## What to improve

The comparison used temporary copies of the local `elevator-trim` and `flap-indicator` projects under `Cessna_182T/30_electrical`. KiCad 10.0.8 rendered eight trim sheets and six flap sheets. The working copies contained local edits. These are visual observations, not findings from ERC or a claim that the circuits are wrong.

| Example | Keep | Improve |
| --- | --- | --- |
| Trim overview, sheet 1 | Separate blocks for the controller, switches, disable logic and current sense | The reader has to match short labels across distant boxes. Show command, interlock and feedback paths. Replace the dense pin paragraph with a pin table. |
| Trim end switches and current sense, sheets 4 and 6 | Similar channels drawn in parallel | Align equivalent parts. Put the connector, conditioning, test node and controller destination in reading order. Show any intentional difference between channels. |
| Trim disable logic, sheet 7 | The design explains why the logic exists. | Put the normal state and the effect of an open loop beside the logic. Give other details a requirement reference instead of a long paragraph. |
| Flap overview and driver, sheets 1 and 3 | Clear functional separation and named test points | Show both motor channels as paths, not lists of labels. Associate each bypass capacitor with its supply pin. Show the purpose of enable resistors and the expected state at each probe. |
| Flap home input, sheet 2 | The optional capacitor has a native do-not-populate flag. | Make the assembly choice and its effect visible. A human change to C401 must survive subsequent edits to the driver. |
| Flap connectors and carrier, sheets 4 and 5 | The physical connectors are explicit. | Distinguish module pin, socket pin, mating face and harness contact. Use unoccupied space for a verified map rather than isolated connector symbols. |

The flap project's `docs/runs/kicad-schematic-reviewer.md` records a conflict between a power note and socket numbering. Use this as a regression case. A note can be wrong even if the netlist is correct. Generate pin tables from connectivity and the reviewed mating map. Never derive a harness pinout from a drawing orientation alone.

## Page one must explain the system

A functional overview should read like the example below. This is a reading order, not an electrical netlist. Generate actual arrows, directions and endpoints only from verified connections.

```text
Power source ───► Distribution ───► Controller and driver rails

Controller ─────► Enable and phase inputs ─────► Motor driver ───► Motor connector
    ▲                                                                  │
    └──────────── Home input conditioning ◄──── Sensor connector ◄──────┘
```

- Give each block a functional title, sheet number and one sentence stating its purpose. Show commands, feedback and power as distinct paths. Include the source, destinations and expected range for each rail.
- Make the main path visible without a global label search. Prefer short explicit connections between adjacent sheet pins. For a long path, show its name, destination sheet and grid reference at each end. Use hierarchical ports for interfaces. Reserve global labels for genuinely global nets.
- Provide a connector index and a service table: connector, physical pin, view, signal, direction, nominal range, destination, test point and requirement. Mark unknown values explicitly. Distinguish electrical direction from mechanical orientation.
- Use the hierarchy for navigation. Split sheets by review task or reusable circuit, not by a fixed part count. Do not create a separate page for a trivial group unless it has an independent interface or review purpose.

## Detail sheets must explain changes

1. Show the signal path left to right. Put supplies above and returns below. Align repeated channels in rows. Keep bypass parts beside the relevant supply pins, series devices on the path and pull resistors toward their rails.
2. Use native symbols, wires, junctions, labels, fields, text and sheet pins. Never flatten editable circuits into bitmaps or graphic lines. Do not rotate or renumber a physical pin to simplify the drawing.
3. Keep wire ends on the connection grid. Prefer two offset T-junctions to an ambiguous four-way crossing. Avoid wires through labels, false junctions, near misses, clipped text, coincident fields and detached pin stubs.
4. Put the reference and value beside the part. Keep sourcing metadata in fields. Show ratings, polarity, active-low meaning, fitted state and critical tolerances where needed. Label reference-only modules distinctly from optional fitted parts.
5. Explain the design locally. For example, identify the purpose of a filter, the calculation behind its values and the test that verifies it. Derive values from current parts. Put long derivations and evidence in the review report.
6. Leave working space beside connectors and repeated channels for a field, probe or extra part. Prefer a larger sheet or a functional split to shrinking text. Check the actual KiCad render at the declared print size and in monochrome. Never rely on colour alone.

## Review a proposed change

For each preview, supply a staged project that opens without a plugin in the selected stock KiCad build. Support this workflow on KiCad 10. Include highlighted renders and an index of changes and findings. Use the sheet instance path and object UUID together. A UUID alone cannot distinguish repeated instances. Show the previous location for a deletion and the proposed location for an addition.

Identify the preview digest for apply and the manifest digest for review. Show the same manifest digest, authority and pending decisions as `inspect`. Follow the [draft marking and approval rules](2026-12-17-copperline.md#drafts-and-decisions). Keep review highlights and draft markings out of editable sources.

For a qualified KiCad 11 profile with schematic support, provide an [optional native editor client](https://github.com/Gopalzz-work/copperline/issues/34). It shows the same bundle through the same engine operations. It is not a Phase 1 prerequisite.

- Select and zoom to changed objects in the matching document and sheet instance. List findings and open the corresponding evidence. If the editor is busy or the document differs, report the problem instead of selecting a different object.
- Show the digest and scope before requesting review. The client can start the trusted human action. A toolbar click, plugin call or agent request cannot approve or waive a finding.
- Use the engine transaction for apply. Never write over an open document. Require the engineer to save and close it first. Recheck locks and hashes, then reopen the result or give instructions to do so. A changed input requires a new preview.

## Edit ownership and recovery

Compare three revisions: the last accepted design, the current KiCad files and the proposed change. Match by sheet instance and persistent identity. Do not overwrite files while an editor has them open.

| Human action in KiCad | Response on the next run |
| --- | --- |
| Move a block, value field, label or wire without changing connectivity | Preserve the human geometry. Treat it as fixed unless the person requests a new layout. |
| Add a service note | Preserve the text and position. Refresh only explicitly generated fields. Flag a conflicting note for review. |
| Re-annotate a component | Retain its identity and update generated references. Never classify the rename alone as rewiring. |
| Change a value, package, wire or fitted state | Show the electrical or assembly difference. Offer to adopt it into the design intent. Recheck affected requirements and variants. |
| Change the same field in TSX and KiCad | Show original, human and proposed values. Stop until a person resolves the conflict. Never overwrite either input silently. |
| Make a change that cannot be expressed in the selected source format | Preserve the KiCad file. Report the unsupported change and block regeneration of the affected scope. |

Never rewrite arbitrary TSX to guess the author's intent. For an adopted change, require a matching source update or a reviewed explicit mapping. Rebuild and compare the affected graph before recording a new baseline. Keep hand edits usable in KiCad even if the optional builder is unavailable.

## Acceptance tests for Phase 1

Use original, redistributable fixtures that exercise the same patterns. Keep the two reference projects outside public CI.

| ID | Exercise | Pass condition |
| --- | --- | --- |
| H1 | Trace a trim command through its interlock and a sense path back to the controller. | A reviewer identifies each sheet, pin and relevant state without searching source files. |
| H2 | Trace one flap motor winding and the home signal. | Both winding ends, the driver outputs, the connector view and the home test point are unambiguous. A disputed harness map is marked unverified. |
| H3 | Move a channel, add a note and change a fitted state in KiCad. Regenerate an unrelated block. | No unrelated movement, lost text, silent assembly change, renumbering or UUID churn. The fitted-state change requires reconciliation. |
| H4 | Change one filter value in one of two similar channels. | Only that channel and its dependent evidence change. The other channel and unrelated sheets remain byte-identical. |
| H5 | Introduce an overlapping value, false junction, repeated reference and stale pin table, one at a time. | Each fault produces a finding with a sheet and object. No readability score can cancel the fault. |
| H6 | Open, save and reopen in stock KiCad. Export the full project for review. | No rescue prompt or missing project-local symbol. Connectivity and reviewed geometry survive. All sheet destinations resolve. |
| H7 | Lay out a controller, repeated input channels and a driver twice from identical inputs. | Both runs give the same geometry. The reviewer can follow the main and feedback paths. The detail sheets use the approved regions without overlaps. |
| H8 | Reformat a sheet with an existing open pin and an unfitted part. Export, re-save and check it again. | The pin index agrees with the exported netlist. Symbol and pin identities, fitted states, connectivity and ERC findings stay unchanged. A new violation fails the check. |
| H9 | Preview a change in one repeated sheet, an addition and a deletion. Open the staged copy in stock KiCad 10 without a plugin. | The index and highlights identify the correct instances and locations. The manifest digest matches `inspect`. Draft markings appear only on derived outputs. |
| H10 | On a qualified optional client, focus the change, try a different document, request approval through the plugin alone and try apply under an editor lock. | Only the matching object receives focus. Neither approval nor a locked write succeeds. After a valid apply, the reopened project shows the change. |

For a comparative review, give engineers equivalent, unfamiliar tasks on the baseline and candidate drawings. Alternate the order. Record wrong answers, time to a correct answer, sheet changes and unintended edits. Require correct traces and zero lost edits first. Then compare median time and sheet changes. Report measured improvements, not an assumed multiplier.
