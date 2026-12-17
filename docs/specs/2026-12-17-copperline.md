# Copperline specification: from a design brief to KiCad

**Status: target design, not implemented.** The first release must produce a useful schematic without a PCB engine. The second adds board design and manufacturing outputs. Both use one portable ISO C11 engine. Copperline requires no Python runtime.

Read the [architecture](../architecture.md), [glossary](../../GLOSSARY.md), [professional design checks](../research/professional-checks.md) and [kit reuse decisions](../research/kicad-kit.md). The [earlier specification](../history/2026-12-16-spec.md) preserves the original research, not current requirements.

## Scope and authority

Start with two- and four-layer panel electronics: power supplies, connectors, switches, encoders, displays and controllers. Preserve faceplate dimensions, fixed controls and human edits. Produce normal, editable KiCad 10 projects. Pin the supported KiCad build and library revisions before accepting a project for writing.

The AI agent interprets the brief and proposes a circuit. Copperline validates structured inputs, computes constraints, generates files and records evidence. A human engineer approves designs and exceptions. Neither an agent nor a successful tool run can grant approval. Do not claim RF, high-speed, EMC, regulatory or safety certification from these checks.

## Interactive performance

Optimize for the time it takes a person to inspect, change and review a circuit. A small edit must not cause a whole-project layout or wait for simulation. Report pending checks explicitly. Never reduce accuracy, skip checks or reuse stale evidence for speed. See the [proposed latency budgets and benchmark protocol](../architecture.md#performance-acceptance).

## Inputs and ownership

| Input | Authority | Required behaviour |
| --- | --- | --- |
| Design brief | Person | Keep the original text. Link requirements to its clauses. Ask about missing limits instead of guessing. |
| `requirements.json` | Reviewed engineering requirements | Give each requirement a stable ID, source, operating conditions, units, limits, verification method, mandatory status and approval stage. |
| `design.tsx` → Circuit JSON | Candidate circuit description | Evaluate [tscircuit](https://github.com/tscircuit/circuit-json) first. Define components, hierarchy and connections once. Do not maintain a parallel handwritten netlist. |
| Project part records | Reviewed manufacturer evidence | Identify exact orderable part, package, pin map, symbol, footprint, data sheet revision, source, hash and applicable model. |
| Design and fabrication profiles | Engineer and fabricator | Separate electrical limits, process capabilities and preferred standard-price settings. Identify material, stackup, copper and process revision. |
| KiCad project | Current editable design | Preserve identities, manual layout and unknown syntax. Resolve electrical differences with the design intent before writing. |

**Language decision is conditional.** Run the [TSX trial](../research/professional-checks.md#candidate-schematic-input-tscircuit) before committing to a language. Compare part identities, pin numbers, hierarchy and connectivity with an independently reviewed fixture. Also test missing ports and unsupported constructs. If the trial fails, report the specific loss before proposing another language. Do not start a custom language in parallel.

Example requirement, not a default for other designs:

```json
{
  "id": "PWR-01",
  "source": "brief#output",
  "subject": "+5V",
  "conditions": {"input_V": 24, "load_A": 2, "load_mode": "continuous", "ambient_C": 25},
  "measurement": "steady_state_voltage",
  "limits": {"min": 4.75, "max": 5.25, "unit": "V"},
  "verification": ["ngspice:dc-load", "bench:dc-load"],
  "required_at": {"schematic": ["ngspice:dc-load"], "production": ["bench:dc-load"]},
  "mandatory": true
}
```

A pass at this operating point says nothing about other loads, transients or temperatures. Track each required case separately.

## Phase 1 — Schematic engine

### 1. Resolve the circuit and its parts

1. Validate units, ranges, hierarchy, pin identity, net names and electrical roles. Reject ambiguous references and duplicate identities. Report unresolved requirements by ID.
2. Offer reviewed blocks for common circuits. Each block records parameter bounds, source evidence, required external parts, layout constraints and tests. Keep unreviewed candidates separate. Recheck a block in its actual operating conditions.
3. Ship configuration and setup instructions for the [datasheets.md MCP integration](https://datasheets.md/). The agent retrieves evidence with the user's authorization. Keep credentials outside the engine. Support reviewed local records and offline replay. Do not redistribute private documents or restricted models.
4. Check the manufacturer's pin table against symbol pins and footprint pads. Include exposed pads, alternate packages, multiple units, polarity, unconnected pins and supply pins. Distinguish recommended operating limits from absolute maximum ratings. Record the page or table behind each critical value. A changed part record invalidates its sign-off.
5. Optionally query the JLCPCB API for exact part matches and available stock. Record quantity needed for the build, provider ID, timestamp and any available price, currency, quantity break or assembly information. Verify supported fields and access terms before implementing the adapter. Report stale, ambiguous, offline or unavailable results as unknown, never as zero stock or success. Never order or silently substitute a part. Recheck any proposed replacement.

### 2. Generate a reviewable schematic

Apply the [human review and editing requirements](schematic-editing.md). Stock KiCad must be sufficient for a human to trace, edit and save the circuit. A local change must stay local. The next generation must preserve unrelated user geometry, notes, identities and fitted states.

- Group components by function. Prefer left-to-right signal flow, power above and ground below. Use hierarchical sheets for large blocks. Place decoupling beside the pin it serves. Label inter-block nets explicitly.
- Route short orthogonal wires on the symbol grid. Avoid four-way junctions, hidden connections, overlapping text, near-miss wires and labels that accidentally merge nets. Only mark intentionally unused pins as no-connect.
- Preserve stable references and project-local symbols. Show design revision, sheet index, block purpose, calculated values and sources. Produce SVG or PDF for human review. Report readability findings by sheet and object. A high score cannot cancel an electrical error.
- Reopen the staged files. Run KiCad ERC and export a netlist. Compare sets of connected component pins, including hierarchy, against the validated intent. A successful parse or a zero-error ERC alone does not establish equivalence.

### 3. Check electrical behaviour

| Check | Required evidence when applicable |
| --- | --- |
| Rails and interfaces | Worst-case load, source capacity, startup current, logic thresholds, voltage domains, back-power paths, pull-ups and connector pin functions |
| Stress and tolerance | Operating extremes, losses, component tolerance, temperature derating, voltage and current margins, model assumptions and limiting part |
| Protection and faults | Applicable short, open, reverse input, surge and ESD cases. Trace the effect to downstream loads. Identify protection that needs physical testing. |
| ngspice | Test the electrical netlist with mapped model pins, loads, stimuli and numeric limits. Include relevant DC, transient, AC and corner cases. |
| OpenModelica | Test system behaviour such as power sequencing, load transitions, encoder signals and dimming. Map model ports and units to the schematic. Identify any abstracted behaviour. |

Run both simulation suites in Phase 1 for the reference design. Select cases by requirement for each real design. Record model revisions, testbench, solver version, tolerances, measured results and limits. A missing or unsuitable model permits a draft, not a pass. Report missing coverage, non-convergence and invalid measurements distinctly. Never infer protection behaviour from an ideal component. Add sensitivity and Monte Carlo studies after deterministic corner tests. Record seeds and distributions.

### 4. Derive PCB constraints before layout

Assign each net a role and a net class. For each required constraint, record the affected pins or nets, value, units, assumptions, source, calculation method, severity and verification method.

- Derive track width from current, copper thickness, layer, permitted temperature rise and voltage-drop budget. Record the assumed path length. Recheck actual routed lengths, narrow sections, vias and shared returns in Phase 2.
- Derive clearance from the relevant voltage difference, environment, applicable design standard and fabrication limits. Evaluate creepage separately where required. Do not infer insulation safety from copper clearance alone.
- Apply the strictest applicable lower bound and the tightest upper bound. Stop on conflicting bounds. Keep fabrication minima separate from price preferences. Do not promote unverified tables or one project's derating policy to universal limits.
- Emit KiCad project settings and net assignments. Write enforceable net-specific limits to `.kicad_dru` where supported. [KiCad net-class widths and via sizes are defaults](https://docs.kicad.org/10.0/en/pcbnew/pcbnew.html#board-setup-net-classes), not hard limits. Name the separate checker or human review for every constraint KiCad cannot enforce.
- Carry placement and routing relationships across phases: bypass capacitor to supply pin, feedback away from switch nodes, return reference, pair matching, via restrictions, critical paths and test access. Do not invent a numeric distance for qualitative guidance.

### 5. Obtain schematic approval

Deliver the editable `.kicad_sch` sheets, `.kicad_pro`, rules, project libraries, BOM, review drawings, part evidence, simulation reports, requirements matrix and constraint calculations. Include test points, expected readings and a proposed bench procedure. No PCB file or router is required.

The engineer reviews a revision-specific manifest. Phase 2 requires current schematic approval and all mandatory schematic checks resolved. A change to an electrical input reopens affected checks and approvals. Preserve unrelated results only when their inputs are unchanged.

## Phase 2 — PCB engine

1. **Import the approved design.** Check the manifest and compare the board footprint, pad and net mapping with the schematic. Refuse stale inputs. Return electrical changes to Phase 1.
2. **Place parts.** Lock the outline, holes, connector orientation, control locations, height limits and keepouts against the mechanical drawing. Place other parts by block and pin relationship. Check courtyards, polarity, enclosure fit and test access.
3. **Route.** Preserve locked tracks and critical paths. Route sensitive nets under explicit constraints. Send eligible nets to FreeRouting through a bounded adapter. Validate the returned scope before merging. A partial result is not a completed board.
4. **Verify.** Refill zones on a working copy. Run KiCad DRC and schematic parity checks. Check return paths, plane splits, thermal and current capacity, signal integrity, EMI risks, copper bottlenecks, silk clearance, annular rings, finished holes and assembly orientation. Require specific evidence or a review for checks outside DRC.
5. **Prepare fabrication.** Require zero ERC and DRC errors, no unrouted connections, matching netlists, current evidence and complete BOM fields. Check the selected fabrication process and assembly variant. Verify that test equipment can reach each required node or document another detection method.
6. **Prototype approval.** Stage Gerbers, drill, placement data, BOM, drawing PDF, STEP and renders. Check file contents, layer count, polarity and completeness. Include tool versions, input revision, file hashes and exceptions. Publish the reviewed package atomically only after human approval. Preserve the last good package on failure.
7. **Production approval.** Attach measurements from the matching prototype revision. Include startup, load response, temperature and relevant fault and functional tests. Compare readings with the approved limits. A human engineer decides whether to release for production. This is an approval within Phase 2, not another engine phase.

## Evidence and exceptions

Each result records its requirement, affected objects, input hashes, method, evidence location, measured and expected values, and reviewer where applicable.

| State | Meaning |
| --- | --- |
| PASS | Valid evidence meets the specified limit. |
| FAIL | Evidence demonstrates a violation. |
| NOT CHECKED | Evidence is missing, invalid, incomplete or stale. Include the reason. |
| NOT APPLICABLE | The condition does not apply. Record the reason. |
| WAIVED | A human engineer accepted a specific exception. Retain the original result, rationale, risk, scope, revision and expiry condition. |

Block approval for an unresolved mandatory result. Never turn an exception into a pass. A waiver cannot establish file integrity, authorize its own approval, bypass a broken transaction or substitute for required physical validation. Keep ordinary design changes, requirement changes and engineering decisions distinct in the project history.

## Acceptance tests

| ID | Test | Expected result |
| --- | --- | --- |
| H1–H6 | Run the [human editing exercises](schematic-editing.md#acceptance-tests-for-phase-1) on representative projects. | A person can trace each path, edit it in KiCad and regenerate without losing work. |
| P1 | Replay each interactive benchmark with and without cached work. | Results match full recomputation. Report latency, memory and end-to-end costs separately. |
| S1 | Import a reviewed circuit twice offline, then change one pin in a repeated block. | Stable identities and connections on replay. Only the intended connection changes. Unsupported input fails explicitly. |
| S2 | Swap two footprint pads or move a label to the wrong net. | Pin mapping or independent netlist comparison blocks approval, even if ERC passes. |
| S3 | Remove a required model, then supply a model that exceeds a limit. | Draft allowed. First result NOT CHECKED, second FAIL. Neither grants approval. |
| S4 | Use a stale stock response or disable network access. | No substitution or fabricated availability. Electrical checks still run offline. |
| S5 | Change copper thickness or a data sheet revision after approval. | Affected evidence becomes stale. The old handoff cannot start layout. |
| B1 | Route below a required minimum, then below the preferred width but above the minimum. | Only the first violates that limit. Test each supported layer and copper combination. |
| B2 | Replace a known DRC violation with a new one of the same count. | Detect the new violation. A baseline does not authorize release. |
| B3 | Move a locked connector, interrupt routing or omit a drill file. | Refuse the change or release. Preserve user files and the last good package. |
| B4 | Supply simulation results without the required bench readings. | Production approval remains blocked. |
| A1 | Submit an approval through an agent or replay it on changed inputs. | Reject it. Keep the previous decision and its evidence in history. |

The [architecture](../architecture.md#verification-on-github-hosted-runners) specifies the software checks. The [worked example](../research/professional-checks.md#example-a-24-v-to-5-v-supply-rated-for-2-a) distinguishes a calculation, a simulator result and a bench measurement.
