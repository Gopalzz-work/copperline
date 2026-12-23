# Proof of a board with KiCad

## Added

- The engine reads the design rules report of KiCad 10, adds a canary to a copy of the board and of the rules, writes the stricter rules files, compares findings by object and writes `copperline.board-proof.v1`. The command that starts KiCad waits for the runner of ticket #16. [Issue #55](https://github.com/Gopalzz-work/copperline/issues/55).

## Not verified

- The proof ran with KiCad 10.0.9 on Linux only, started by a test script.

## Documents

| Question | Read |
| --- | --- |
| How does Copperline prove a board with KiCad? | [Proof of a board with KiCad](../board-proof.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/proof.md) |

## Manual C review

This review covers `board_drc*.c`, `board_rules*.c` and `board_proof*.c`. It does not cover the shared files `json_scan` and `sink`. `json_pull` and `index_sort` are exact copies of Phase 1 files that are not on this branch yet. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Recursion and loops | No function calls itself. The input length, a fixed capacity or a fixed table bounds each loop. The comparison of rule limits uses at most 8,192 x 8,192 / 2 steps. |
| Memory | No allocation. The caller owns the reports, the result and the work areas. One report has about 2.7 MB, one result has about 3.9 MB, and the work area of the reader has about 1.6 MB. They go in the shared command storage when the command is added. |
| Function pointers (rule 9) | `cp_index_order` takes a comparison function with a context pointer. The four comparison functions are file-local, have no state and do not change their context. |
| Integer safety | A limit has at most six decimals and is stored as a 64-bit integer. The reader refuses a number before a multiplication can overflow, and the value is then not known. A length of the project file that is too large becomes the largest integer. |
| Pointers and strings | Findings and rules point into the text that the caller keeps. Each part has a start and a length. |
| Untrusted input | Reports, rules and boards are data. An unknown member, a repeated member, an early end or an unknown rule form is never a pass. |
| Output | Texts of KiCad are written as the JSON strings that KiCad wrote. File names are escaped. |
| Large functions | None. clang-tidy with the Safety-critical policy and Cppcheck give no finding for these files. |
| Assertions | The files have no `assert` at run time. The desktop exception for rule 5 applies. |
