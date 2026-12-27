# Copperline

Copperline turns a design intent into a schematic and then a printed circuit board.

## Language

**Design brief**:
The person's description of the circuit, its operating conditions and its requirements.
_Avoid_: Design intent

**Design intent**:
The structured description of the required circuit, including its parts, connections and constraints.
_Avoid_: Design brief

**Net class**:
A group of nets that share routing settings, such as track width and clearance.

**Layout obligation**:
One measurable statement about the finished board, with a limit, the source of that limit and a checker.

**Layout profile**:
A versioned list of default layout limits with cited sources. An engineer adopts it for a project.

**Canary rule**:
A custom rule that must report a violation on a test copy. It proves that KiCad loaded the rules file.

**KiCad proof**:
A result that the selected `kicad-cli` build confirmed on a copy of the exact board revision.
_Avoid_: Native check

**Schematic approval**:
A person's acceptance of a specific schematic, its electrical constraints and the evidence from its checks.
An electrical change invalidates the approval for the affected design.

**Prototype approval**:
A human engineer's authorization to manufacture a specific revision for physical evaluation.

**Production approval**:
A human engineer's authorization to manufacture a verified revision for production after reviewing physical test results.

**Waiver**:
A human engineer's recorded acceptance of a specific exception, its risk and the conditions under which it remains valid.
_Avoid_: Pass

**Part record**:
The reviewed manufacturer data for one orderable part in one package, with its source, pin table and ratings.
_Avoid_: Data sheet

**Stock symbol**:
A symbol in an official KiCad library of the selected installation.

**Verified match**:
A stock symbol and a footprint that agree with a complete part record.
A verified match is not an approval.

**Confirmed miss**:
The result of a complete search that found no compatible stock symbol for a complete part record.
Each stock symbol has a proved difference, or a reviewed rejection covers the open symbols.

**Open symbol**:
A stock symbol that no proved difference rules out for a part record. It blocks a confirmed miss.

**Schematic plan**:
The input that joins a circuit to part records. It gives the part, value and fitted state of each component, the reused sheets, and the pins that stay open on purpose.
_Avoid_: Netlist, layout

**Stock symbol placement**:
The use of an official symbol without a change and without a copy in the project library.

**Kept symbol**:
A local symbol of an earlier revision that a new revision uses without a change, also after an edit by hand.

**Readback comparison**:
The check that finds the parts, pins and nets again from the staged files and compares them with the input before publication.
_Avoid_: Electrical rules check

**Reviewed rejection**:
The statement of a named reviewer in a part record that no open symbol is correct. It is bound to one complete list of open symbols.
_Avoid_: Approval, signature

**Unresolved evidence**:
Missing, conflicting or changed evidence, or an incomplete search. It permits no selection and no new symbol.

**Rail**:
A net that supplies power to parts. It has one source, one return and a voltage range for each operating case.
_Avoid_: Power net

**Rail model**:
The input that states the sources, loads, logic levels, connector roles and power sequences of a circuit, with evidence and a review for each statement.
_Avoid_: Netlist, simulation model

**Return**:
A net that takes the current of one or more rails back to their sources.

**Margin**:
The distance from a value to its limit in the worst case. A negative margin is a failure.

**Limiting part**:
The part and pin that set the limit of a result.

**Stress model**:
The input that states the ambient temperature, the derating policy, the limits of each part, the protection parts and the faults of a circuit, with evidence and a review for each statement.
_Avoid_: Simulation model

**Derated limit**:
The limit of a part after its manufacturer curve and the project policy. It is not above the nominal rating.
_Avoid_: Absolute maximum

**Withstand voltage**:
The voltage that a pin survives during a fault. It is not an operating limit.

**Coincident peaks**:
Peak currents that occur at the same time. Each rail states whether its peaks can coincide.

**Back power**:
Current that a signal pin gives to a part that has no supply.

**Stale review**:
A review of a statement that changed later. It does not support a result.

**Constraint model**:
The input that states the net classes, the budgets, the calculation methods, the distances and the obligations of a layout, with evidence and a review for each statement.
_Avoid_: Design rules, rule file

**Process profile**:
The limits and the price preferences of one revision of a board process.
_Avoid_: Fabrication rules

**Price preference**:
A value that costs less. It has an effect on the defaults of the router and is never a limit.

**Obligation**:
A requirement for the layout that the engine records and does not check. It names the check or the person that closes it.
_Avoid_: Rule, constraint

**Part binding**:
The hashes, the selected symbol and the pin map of one part check. A later check uses it to find changes.
_Avoid_: Approval

**Server root**:
The one directory from which the MCP server reads projects, records and requirements.
_Avoid_: Workspace, sandbox

**Outstanding item**:
An open check, a question or missing information in a tool result, with a stable ID.

**Unverified claim**:
A statement of a record or of the caller that Copperline repeats but did not verify, for example the name of a reviewer.
_Avoid_: Evidence, approval

**Expectation**:
A reviewed file that says which sheets, parts, connected pins and findings KiCad must read from a project.
It comes from a schematic plan or from an accepted project, never from the project under test.
_Avoid_: Snapshot, golden file

**Finding**:
One result of the electrical rules check of KiCad. Its identity is the rule, the severity, the sheet and the objects.
_Avoid_: Error count

**Upgrade check**:
The comparison of a project with its copy that a selected KiCad saved. It gives one verdict and does not adopt the copy.
_Avoid_: Migration

**Source evidence**:
A stored expectation of the project before an upgrade. It is valid only for the same files, KiCad build and libraries.

**Reference circuit**:
A circuit pattern with stated operating limits, evidence and tests. An instance is one use of that pattern in a design.

**Circuit review**:
The recorded statement of an engineer about one exact content of a reference circuit. A changed circuit has no review.
_Avoid_: Signature

**Local edit**:
A change of one pin in one instance of a reference circuit. The circuit review does not cover it.

**Reference binding**:
The digests of one accepted check of a design with reference circuits. A later check uses it to name the items that need a new review.
_Avoid_: Approval

**Review file**:
The file that joins the requirements of a design to its inputs, its evidence and the decisions that a person must make.

**Manifest**:
The digest of all inputs, all evidence and the state of each result of one revision. An approval is for exactly one manifest.
_Avoid_: Version, preview digest

**Review item**:
One decision that a person must make about a revision, for example about one part. It has its own digest.

**Decision record**:
One entry in the history of a review: an approval, a rejection, a waiver or a reopening. It never changes.

**Approver**:
A person whose public key an administrator put in the list of approvers of a computer.
_Avoid_: Reviewer, for a name without a proof
