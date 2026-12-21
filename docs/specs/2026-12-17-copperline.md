# Copperline specification: from a design brief to KiCad

**Status: target design, not implemented.** The first release must produce a useful schematic without a PCB engine. The second adds board design and manufacturing outputs. Both use one portable ISO C11 engine. Copperline requires no Python runtime.

Read the [architecture](../architecture.md), [glossary](../../GLOSSARY.md), [professional design checks](../research/professional-checks.md) and [kit reuse decisions](../research/kicad-kit.md). The [earlier specification](../history/2026-12-16-spec.md) preserves the original research, not current requirements.

## Scope and authority

**Prerequisite:** Install a supported KiCad release (initial target: KiCad 10), including `kicad-cli` and the official symbol and footprint libraries. Copperline does not require the GUI to be running. Check the installation and library access before opening a design session. Report missing or incompatible dependencies as an environment error. Do not change design files or generate substitute symbols to bypass this error.

Start with two- and four-layer panel electronics: power supplies, connectors, switches, encoders, displays and controllers. Preserve faceplate dimensions, fixed controls and human edits. Produce normal, editable KiCad projects. Record the selected KiCad build and library revisions before accepting a project for writing.

The AI agent interprets the brief and proposes a circuit. Copperline validates structured inputs, computes constraints, generates files and records evidence. A human engineer approves designs and exceptions. Neither an agent nor a successful tool run can grant approval. Do not claim RF, high-speed, EMC, regulatory or safety certification from these checks.

## Implementation and independent review

The [Phase 1 specification](https://github.com/Gopalzz-work/copperline/issues/1) and its native sub-issues define the work.
Use the [Copperline ticket workflow](../../.agents/skills/copperline-spec/SKILL.md) for `/implement-spec` and `/skill:implement-spec`.
The coordinator selects eligible tickets from the live graph and the [integration progress record](../../.agents/skills/copperline-spec/progress.md).
A verified commit on the same integration branch can satisfy an open Phase 1 dependency for scheduling only.
Preserve GitHub relationships and keep production work separate from prototype experiments.

- Assign each unblocked ticket or correction to a fresh [Copperline implementer](../../.agents/agents/copperline-implementer.md).
  Map each criterion to a functional test, including refusal and recovery cases.
- Give a separate [read-only reviewer](../../.agents/agents/copperline-reviewer.md) the exact candidate diff and evidence.
  Require a new review after changes and a final review of the complete integration diff.
  A missing role, incomplete review or unresolved defect blocks integration.
- Separate local functional results from [mandatory GitHub-hosted verification](../architecture.md#verification-on-github-hosted-runners).
  Neither a local pass nor an agent review authorizes production merge, engineering approval or a waiver.

## Changing KiCad versions

Installing a new KiCad release must not change an existing project. Engineers should not need to edit paths in scripts or change a global default.

1. **Inspect.** Show the project’s recorded version, available installations, selected CLI, library revisions and supported operations. Prefer the recorded toolchain. If it is missing, name the missing dependency and offer compatible choices. Never silently select the newest release.
2. **Preview.** Select a target once for the project. For a verified patch with unchanged formats and libraries, check compatibility without rewriting the design. Otherwise, stage the full hierarchy, project settings, rules, local libraries and tables in a separate directory. Never open the original for conversion.
3. **Review.** Show changed files, library substitutions, new or removed findings and affected approvals. Compare the source and target pin graphs, symbol identities, fields, fitted states and rendered sheets. A conflicting change or an incomplete comparison blocks adoption.
4. **Adopt or keep the original.** Require explicit confirmation of the exact preview. Record the target in the verified copy. Retain the original revision and its toolchain selection. A changed input, lock or toolchain requires a new preview.

A missing source installation may use matching, previously verified baseline evidence. Without either, allow inspection only. Never treat a missing library as a reason to generate replacement symbols. Keep unknown newer formats read-only. To go back, reopen the retained revision with its original toolchain. Do not attempt a lossy downgrade.

Phase 1 must not migrate a schematic independently of an existing board if that would break project compatibility. Report the unsupported scope and keep the project unchanged.

### Qualify a candidate build ([#35](https://github.com/Gopalzz-work/copperline/issues/35))

Qualification tests a toolchain, not a customer project. Run the current and candidate profiles in separate workspaces on the same redistributable fixtures. Compare startup, symbol resolution, renders, netlist export, ERC, re-save, relocation, physical pin sets and expected failures. Report differences by operation and finding ID. Record the build ID, installer hash and library fingerprints per platform, plus the report hash.

- Check daily for new stable builds. For a passing patch, open a data-only pull request with the qualification report within one day. Require human review before promotion. On failure, open an issue with the differences instead. Keep publication separate from read-only pull request checks. Never change a project's selection automatically.
- Run weekly tests on prereleases for information only. They cannot promote a build or block the current release. Local `qualify --candidate` success permits isolated drafts only, not an approved handoff. Unknown formats stay read-only.
- Trial the KiCad 11 headless API separately. Compare cold and warm times, findings and exported pin sets with the CLI. Adopt an operation only on a qualified profile with equivalent results. Keep the CLI path independent of the trial and the optional editor client.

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
2. Offer reviewed reference circuits. Each pattern records its function, parameter ranges with units, sources, required external parts, layout constraints and tests. Compare alternatives using only documented criteria. Cite the source and revision for each trade-off, such as dissipation, noise, cost or part count.
3. Ship configuration and setup instructions for the [datasheets.md MCP integration](https://datasheets.md/). The agent retrieves evidence with the user's authorization. Keep credentials outside the engine. Support reviewed local records and offline replay. Do not redistribute private documents or restricted models.
4. Check the manufacturer's pin table against symbol pins and footprint pads. Include exposed pads, alternate packages, multiple units, polarity, unconnected pins and supply pins. Distinguish recommended operating limits from absolute maximum ratings. Record the page or table behind each critical value. A changed part record invalidates its sign-off.
5. Optionally query the JLCPCB API for exact part matches and available stock. Record quantity needed for the build, provider ID, timestamp and any available price, currency, quantity break or assembly information. Verify supported fields and access terms before implementing the adapter. Report stale, ambiguous, offline or unavailable results as unknown, never as zero stock or success. Never order or silently substitute a part. Recheck any proposed replacement.

#### Compare circuits and parts ([#37](https://github.com/Gopalzz-work/copperline/issues/37))

Given requirement IDs from `requirements.json`, `suggest` returns the same ordered facts through CLI and MCP, including offline. Use the same reviewed patterns for comparison and instantiation. Start with original buck and linear regulators, input protection, an encoder input, a switch matrix, a dimming driver and a protected USB connector.

| Result | What the engineer sees |
| --- | --- |
| Fits its stated limits | Each requested case, the operating point, the reviewed limit and the comparison that establishes coverage. This is not approval. |
| Near miss | The failed limit, its source and the calculated value. Show any additional gaps separately. |
| NOT CHECKED | The missing condition, limit or evidence. Do not count incomplete coverage as a fit. |
| Unreviewed | A separate list, never part of the reviewed fits. |

For each external part, compare reviewed candidates with the calculated limits after derating. Show optional stock data separately. The agent explains the differences. The user chooses. Neither a query nor a choice writes to the project. Preview the selected instance at its actual operating point. Reject use outside the pattern's limits. Require normal checks and an explicit apply request.

#### Reuse part reviews ([#36](https://github.com/Gopalzz-work/copperline/issues/36))

A project can reuse evidence without delegating approval. Pin each shared registry to an exact revision. Keep it separate from the engine. Share only permitted facts and citations, not restricted data sheets, extracts or models.

1. Hash a canonical record of the exact part, package, pins, ratings and their page or table references. Include the data sheet URL, revision and SHA-256, plus symbol and footprint IDs and definition hashes.
2. Use a detached Ed25519 signature for each audit. Cover the record hash, reviewer, date, criteria, notes and audit type. Support full reviews, changes and withdrawals. Include both record hashes in a signed change review. Verify the signature and the full chain of relevant changes offline.
3. Pin reviewer keys by criterion in project policy. Do not inherit trust from another project. Support independent reviewers for selected part classes. Check the required number of distinct reviewers, audit age and withdrawals in the pinned snapshot. Report the snapshot date, not a claim of live revocation status.
4. Distinguish local reviews from imported reviews in the manifest. Show the signer, scope, record, policy and registry revisions. The project engineer must accept the imported reviews explicitly. Still check each instance against the project limits and actual pin and pad mapping.

An altered record, invalid signature, missing criterion, untrusted signer or withdrawn review gives NOT CHECKED with the reason. Block approval until valid evidence replaces it. Never substitute another part. A changed data sheet needs a new full review or a verified review of the changes.

#### Symbol selection and creation

For a new part, **reuse a verified KiCad symbol first. Generate one only if no compatible symbol exists.**

1. Search the installed official KiCad symbol libraries. Consider aliases, package variants and standard generic symbols where applicable. A name match alone is not proof of compatibility.
2. Check each candidate against the exact part record and footprint. Verify pin numbers, functions, electrical types, polarity, exposed pads, supply pins and unit assignments. Reuse a compatible definition without changing it. Set part-specific fields on the instance.
3. If the search completes without a compatible definition, Copperline creates a native, editable symbol from verified manufacturer data. Group pins by function on the KiCad grid. Preserve physical numbering and the relationship between units and the package. Never guess missing pins or use a drawing-only placeholder.
4. Write the fallback to a project-local `.kicad_sym` library. Register it in the project's `sym-lib-table` with a project-relative path. Never write to global or vendor libraries. Include the local library and table in the handoff.
5. Record the selected library ID, source revision, content hash, pin map and reason for generation. Show the symbol and pin comparison for review. Apply the same part checks to both paths. Block schematic approval if the mapping is unresolved.
6. Preserve an existing reviewed selection, including a hand-edited project symbol. On a repeat run, reuse it without duplication. If evidence changes or a new stock symbol becomes available, show the difference before any replacement.

An incomplete search, conflicting pin evidence or an ambiguous package is not a confirmed library miss. Report the reason and request resolution. Symbol generation does not authorize footprint creation or part substitution.

### 2. Generate a reviewable schematic

Apply the [approved layout style](schematic-editing.md#approved-phase-1-layout-style) and the [human editing rules](schematic-editing.md#edit-ownership-and-recovery). Stock KiCad must be sufficient for a human to trace, edit and save the circuit. A local change must stay local. The next generation must preserve unrelated user geometry, notes, identities and fitted states.

- Group components by function. Prefer left-to-right signal flow, power above and ground below. Use hierarchical sheets for large blocks. Place decoupling beside the pin it serves. Label inter-block nets explicitly.
- Route short orthogonal wires on the symbol grid. Avoid four-way junctions, hidden connections, overlapping text, near-miss wires and labels that accidentally merge nets. Only mark intentionally unused pins as no-connect.
- Preserve stable references and project-local symbols. Show design revision, sheet index, block purpose, calculated values and sources. Include SVG or PDF in the [review bundle](schematic-editing.md#review-a-proposed-change). Report readability findings by sheet and object. A high score cannot cancel an electrical error.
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

#### Hand off sensitive nets and physical checks

Phase 1 specifies **what to verify**. Phase 2 checks the routed board. Link each obligation to its requirement ID, instance, pins or net group, operating case, evidence method and required stage. Record missing inputs as NOT CHECKED. Never infer compliance from a net class, ERC or DRC alone.

| Source | Include in the schematic handoff when applicable |
| --- | --- |
| [#33](https://github.com/Gopalzz-work/copperline/issues/33) Routing scope | Classify every net as locked, rule-driven or router-eligible. For a reviewed layout, reference its revision, anchor pins, keepouts and protected tracks. Keep sensitive nets out of general routing. Mark unsupported ones for manual routing and name the check or review. |
| [#38](https://github.com/Gopalzz-work/copperline/issues/38) RF, DDR and dense BGA | Record impedance targets and tolerances, stackup and reference planes. Identify pair members, bus groups, reference clocks or strobes, length and skew limits. Link package pins to reviewed fan-out patterns and via restrictions. Keep manual constraints visible even without a supported router. |
| [#39](https://github.com/Gopalzz-work/copperline/issues/39) Board physics | Identify critical signal paths, drivers, loads and signal integrity limits. Give rail currents, voltage-drop and current-density limits, hot-part losses, ambient conditions and temperature limits. Identify return paths, critical loops, loop-area risks and required EMC bench tests. |

During profile qualification, test each claimed KiCad rule on a disposable violating fixture, including length and skew where supported. If the profile cannot detect the violation, do not claim enforcement. Phase 2 must run headless board checks for signal integrity, power delivery, thermal behaviour and EMC risks. Keep unavailable results NOT CHECKED. Only bench evidence can satisfy an EMC test requirement.

### 5. Obtain schematic approval

Deliver the editable `.kicad_sch` sheets, `.kicad_pro`, rules, project libraries, BOM, review drawings, part evidence, simulation reports, requirements matrix and constraint calculations. Include test points, expected readings and a proposed bench procedure. No PCB file or router is required.

#### Drafts and decisions

[Draft status](https://github.com/Gopalzz-work/copperline/issues/32) belongs to a revision. It does not disable checks. Run all applicable checks without waiting for part, generated symbol or schematic sign-off. Identify each pending decision on dependent results. If a prerequisite is missing, report NOT CHECKED and continue independent checks. Never guess missing data or bypass a write restriction.

- Keep decisions (`PENDING`, `APPROVED`, `REJECTED`, `SUPERSEDED`) separate from [evidence states](#evidence-and-exceptions). Compute `authority` for the requested stage. Return `approved` only if all required decisions are current and approved, and all mandatory results for that stage are resolved. Otherwise return `draft`. Never accept authority from the caller.
- `inspect decisions` groups pending items by manifest. Show changes since the last approved revision, risks and what each item blocks. A trusted human interface may approve a displayed set in one action. Bind each decision to the exact digest, scope and reviewer. A batch approval cannot create a waiver.
- Mark derived draft drawings, reports and export directories `DRAFT, NOT APPROVED` with the manifest digest. Keep the marking outside the hashed content and native KiCad sources. Approval alone changes neither the design nor the check inputs.
- Refuse an approved handoff or release export from a draft with exit `3`. List blocking decisions and unresolved mandatory results for that stage. Require current schematic approval for Phase 2. A provisional board preview is outside Phase 1.

Revalidate the manifest before approval and handoff. A change invalidates dependent evidence and approvals. Reject decisions for the old digest. Reuse complete results only when all their inputs still match.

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

Block approval for any unresolved mandatory result due at that stage. Show later board and bench obligations separately. Never turn an exception into a pass. A waiver cannot establish file integrity, authorize its own approval, bypass a broken transaction or substitute for required physical validation. Keep ordinary design changes, requirement changes and engineering decisions distinct in the project history.

## Acceptance tests

| ID | Test | Expected result |
| --- | --- | --- |
| W1 | Request an open dependency before integration, after integration and after verification. Change the tip or invalidate the evidence. | Only verified work on the same integration can satisfy an open dependency. Stale, missing or foreign evidence blocks dispatch. The issue stays open. |
| W2 | Omit the candidate diff, change a reviewed revision or withhold hosted results. | The reviewer reports incomplete input, the new diff requires review, and missing mandatory hosted evidence blocks production merge. |
| W3 | Replay a fixed defect and vary the input or environment. | A required [CI property](../agents/regression-properties.md) catches the old defect and passes on the fix. |
| H1–H10 | Run the [human editing exercises](schematic-editing.md#acceptance-tests-for-phase-1) on representative projects. | A person can trace and review each change, edit in stock KiCad and regenerate without losing work. Test the optional client separately. |
| P1 | Replay each interactive benchmark with and without cached work. | Results match full recomputation. Report latency, memory and end-to-end costs separately. |
| S1 | Import a reviewed circuit twice offline, then change one pin in a repeated block. | Stable identities and connections on replay. Only the intended connection changes. Unsupported input fails explicitly. |
| S2 | Swap two footprint pads or move a label to the wrong net. | Pin mapping or independent netlist comparison blocks approval, even if ERC passes. |
| S3 | Remove a required model, then supply a model that exceeds a limit. | Draft allowed. First result NOT CHECKED, second FAIL. Neither grants approval. |
| S4 | Use a stale stock response or disable network access. | No substitution or fabricated availability. Electrical checks still run offline. |
| S5 | Change copper thickness or a data sheet revision after approval. | Affected evidence becomes stale. The old handoff cannot start layout. |
| S6 | Remove the CLI, use an incompatible version or make the official libraries unreadable. | Report an environment error. No design or library writes and no fallback generation. |
| S7 | Resolve a standard generic part and a supported multi-unit IC alongside an incompatible near match. | Reuse compatible stock symbols. Reject the near match. Do not generate duplicate symbols or modify installed libraries. |
| S8 | Supply a verified part with no compatible stock symbol. Generate twice, move the project and reopen it in stock KiCad. | One local definition resolves without rescue. The expected pins, units and pad map survive ERC, netlist comparison and re-save. |
| S9 | Remove a required pin from the evidence, then test a manually edited local symbol. | Report the evidence gap and block approval. Never invent the pin or overwrite the engineer's work. |
| S10 | Compare 24 V to 5 V at 2 A, then 50 mA. Use a reviewed linear pattern with a 1 W loss limit and negligible quiescent current. Replay offline. | The buck fits at 2 A. Linear loss is 38 W (near miss), then 0.95 W (fits if other limits hold). CLI and MCP agree. No writes. |
| S11 | Remove a limit, add an unreviewed pattern and vary stock. Select a part outside its derated limit. | Missing evidence and unreviewed items stay separate from fits. No automatic substitution. The invalid instance fails before apply. |
| S12 | Import a reviewed part into a second project offline. Require two reviewers. Test a duplicate signer, a bad signature, an untrusted key and a withdrawal separately. | Valid audits need no re-entry. The manifest identifies both reviewers and criteria. Each invalid case gives NOT CHECKED with a reason and blocks approval. |
| S13 | Alter the part record or data sheet. Supply a signed change review against the wrong base, then the correct base. | Invalidate the old review. Reject the wrong base. Recheck affected instances before accepting fresh evidence. |
| S14 | Without a board, supply a locked pattern, a sensitive pair, a DDR group, BGA pins and an ordinary net. Simulate a profile that ignores skew. | Preserve anchors, pin groups and limits. Only the ordinary net is router-eligible. Report missing enforcement and the manual route or separate check. |
| S15 | Export a critical signal, hot regulator, loaded rail and switching loop with no board or bench data. | Trace each budget and later check to its pins and operating case. No physical pass from a calculation or clean ERC. EMC still requires a bench test. |
| S16 | For each rule claimed by a profile, run a compliant fixture and a copy with one violation. | The named checker detects the offending net and limit only in the changed copy. A missed violation disqualifies the enforcement claim. |
| K1 | Install a second KiCad release, reorder PATH and relocate the project. | The recorded version still wins. A missing or ambiguous installation produces recovery instructions, not a silent switch. |
| K2 | Select a verified patch with unchanged file formats and libraries. | No schematic or library rewrite. Recheck tool-dependent evidence and record the exact selected build. |
| K3 | Preview an upgrade with a nested sheet, multi-unit part and project-local symbol. | After reopening, the copy resolves without rescue. Pin sets, IDs, fields and fitted states match. Original files stay byte-identical. |
| K4 | Test an unsupported version, changed pin map, missing library, stale preview and interrupted conversion. | Refuse adoption. Preserve original files and the previous selection. No regenerated replacement symbols or inherited approvals. |
| K5 | Compare a compatible patch, a wrong library fingerprint and a failing prerelease on isolated fixtures. | Only the compatible patch qualifies for a data-only proposal. Record differences. No automatic promotion, project change or prerelease veto. |
| K6 | Try an approved handoff with only local qualification. Give the experimental API a different ERC finding from the CLI. | Refuse the handoff. Do not adopt the divergent operation. The supported CLI still works. |
| B1 | Route below a required minimum, then below the preferred width but above the minimum. | Only the first violates that limit. Test each supported layer and copper combination. |
| B2 | Replace a known DRC violation with a new one of the same count. | Detect the new violation. A baseline does not authorize release. |
| B3 | Move a locked connector, interrupt routing or omit a drill file. | Refuse the change or release. Preserve user files and the last good package. |
| B4 | Supply simulation results without the required bench readings. | Production approval remains blocked. |
| A1 | Submit an approval through an agent or replay it on changed inputs. | Reject it. Keep the previous decision and its evidence in history. |
| A2 | Run `check all` on the reference design with only human decisions outstanding. Request an approved handoff and a release export. | All checks run. Return `ok: true`, `complete: true`, `authority: draft` and the pending list. Mark every derived draft output. Both gated requests exit 3. |
| A3 | Reject a required decision. Then obtain all required human approvals on a valid unchanged manifest. Change one input and retry the old approval. | Rejection blocks handoff. Approval alone permits handoff without rerunning checks or changing source bytes. The edit invalidates only dependent results and blocks replay. |

The [architecture](../architecture.md#verification-on-github-hosted-runners) specifies the software checks. The [worked example](../research/professional-checks.md#example-a-24-v-to-5-v-supply-rated-for-2-a) distinguishes a calculation, a simulator result and a bench measurement.
