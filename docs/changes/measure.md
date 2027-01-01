# Layout measurements

## Added

- Added checkers for 72 layout rules in 16 families, measured on the filled copper of the board. A result has the value with its error, the limit with its source, the places, the number of examined and skipped objects, and a note. No command uses the checkers yet. [Issue #58](https://github.com/Gopalzz-work/copperline/issues/58).
- A failed measurement also gives the edits that correct it, if the engine can calculate them: move a part or a via, add a via or a track, change a width, or delete a track. The result has the value after these edits.
- After an edit, only the measurements that read a changed object run again. They give the same answer as a complete check.
- The voltage drop and the temperature of copper and parts cannot pass yet, because nobody gives the cooling of the board and the plating of the vias. They only find a certain failure.

## Documents

| Question | Read |
| --- | --- |
| Which rules are measured, and how? | [Layout measurements](../layout-measurements.md) |
| What does one rule count, and what are its limits? | The pages in [measurements](../layout-measurements.md#rules) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/measure.md) |

## Manual C review

Reviewed files: `measure*.c` and their headers. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Memory (rule 3) | No function allocates. The caller gives one `CpMeasure` of about 597 MiB in static storage. All stores in it have a fixed size. If one is full, the measurement has no value, or the store starts again. |
| Stack | The largest frame has 9,808 bytes. The deepest path from `cp_measure_judge` needs 20,912 bytes, so a caller has less than 11,856 bytes for its own path. Each path of the program is below 32,768 bytes (GCC, `-O3`, `stack-use.sh`). |
| Recursion and loops (rules 1 and 2) | No function calls itself. Each loop has a limit from a count of the board or a constant. |
| Function pointers (rule 9) | None. A switch selects the checker of a rule. |
| Function size (rule 4) | No function has more than 60 lines, and no more than three nested levels. |
| Integer safety | Coordinates are checked by the geometry before use. Products of lengths use `int64_t` or `double`. A `double` is checked for its range before it becomes an integer. |
| Floating point | Values with `double` have an error that includes their rounding. |
| Proven values | `measure_proof.c` has one table with the condition for each of the 72 rules: the steps, and the directions in which more copper and less copper can change the value. A rule without a row, a step without a result and unknown copper that can correct the value give no result. |
| Fills that are not current | The engine cannot find an old or a missing fill. So the caller states with `CpMeasureRevision.filled` that KiCad filled all zones of exactly this board, and each edit removes the statement. Without it, `measure.c` gives each rule that can depend on fills the state `not_checked`, with its value only as an estimate in its own field. The table in `measure_proof.c` has the reason for each rule that does not depend on fills. |
| Old results | Each measurement has a list of what it read. The hash of each object finds a change. The tests compare each result after an edit with a new complete measurement. |
| Shared work space | One measurement runs at a time. A function that uses a shared array fills it first. |
| Untrusted data | Names of the board go into a correction only as checked UTF-8 with JSON escapes. A name that does not fit is left out completely with its correction. |
| Similar parameters | Structures join parameters of one type. No line has a suppression for a tool. |
| Assertions (rule 5) | The files have no `assert`. The desktop exception applies: a wrong argument or a full array gives an incomplete result. |
| Evidence | The `unit_measure_*` cases, also with the address, undefined behaviour and thread sanitizers, the groups for properties of all rules (hidden copper, far copper, parts that are not fitted, the kind of the subject, the order of the file, the same copper, less copper, places of a slot, named objects, worst value, an independent calculation), usual boards with parts of the KiCad library, more than 300 boards with a result from the definition, the paired runs with KiCad 10.0.9, clang-tidy, Cppcheck and the stack check. |
