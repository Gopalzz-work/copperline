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

**Reference circuit**:
A circuit pattern with stated operating limits, evidence and tests. An instance is one use of that pattern in a design.
