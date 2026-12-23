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
