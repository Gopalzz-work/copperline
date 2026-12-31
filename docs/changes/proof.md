# Proof of a board with KiCad

## Added

- The engine reads the design rules report of KiCad 10, adds a canary to a copy of the board and of the rules, writes the stricter rules files, compares findings by object and writes `copperline.board-proof.v1`. [Issue #55](https://github.com/Gopalzz-work/copperline/issues/55).

- `copperline check board` proves a board with KiCad. KiCad works on private copies. `--baseline` compares the findings with an earlier state of the board. [Issue #55](https://github.com/Gopalzz-work/copperline/issues/55).

- The tool `prove_board` gives the proof to agents. `copperline check board` writes a short report with pages, and `--report full` writes the complete record. [Issue #55](https://github.com/Gopalzz-work/copperline/issues/55).

## Changed

- A request to stop `copperline check board` always removes the private copy of the project, also between two checks of KiCad. The result is the error `stopped`.

- Copperline can start a program with 12 arguments, not 8, and a design rules check of KiCad has up to 30 minutes.

- `copperline check board` makes no private copy in the libraries of an installed KiCad (`invalid_destination`). It stops with `limit_exceeded` if [the search for installations](../inspect-cli.md#commands-that-need-the-complete-search) reached a limit. This is the rule of version 1.0.0 for the other checks. [Issue #140](https://github.com/Gopalzz-work/copperline/issues/140).

## Not verified

- The proof ran with KiCad 10.0.9 on Linux only.

## Documents

| Question | Read |
| --- | --- |
| How does Copperline prove a board with KiCad? | [Proof of a board with KiCad](../board-proof.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/proof.md) |

## Manual C review

This review covers `board_drc*.c`, `board_rules*.c` and `board_proof*.c`. It does not cover the shared files `json_scan`, `json_pull`, `index_sort`, `sink` and `kicad_run`. No human review is recorded.

| Subject | Review result |
| --- | --- |
| Recursion and loops | No function calls itself. The input length, a fixed capacity or a fixed table bounds each loop. The comparison of rule limits uses at most 8,192 x 8,192 / 2 steps. |
| Memory | No allocation. The caller owns the reports, the result and the work areas. One report has about 2.7 MB, one result has about 3.9 MB, and the work area of the reader has about 1.6 MB. The command has six reports of 32 MiB of text at most, for a board and its earlier state. All are in the shared command storage. The board itself is in the board workspace, one at a time. |
| Files | The files of the project are opened for reading only. The project is that of the given path, and a link to a board is refused. A private file is created new in a directory that only this user can read, and an existing file is an error. A sheet path with `..` or an absolute path is refused before the copy. |
| Programs | KiCad is started without a shell, with a fixed list of arguments. The end of the time limit, a signal and an exit code are different errors. |
| Function pointers (rule 9) | `cp_index_order` takes a comparison function with a context pointer. The four comparison functions are file-local, have no state and do not change their context. The sink of a private file calls one file-local function that writes a block. |
| Integer safety | A limit has at most six decimals and is stored as a 64-bit integer. The reader refuses a number before a multiplication can overflow, and the value is then not known. A length of the project file that is too large becomes the largest integer. |
| Pointers and strings | Findings and rules point into the text that the caller keeps. Each part has a start and a length. |
| Untrusted input | Reports, rules and boards are data. An unknown member, a repeated member, an early end or an unknown rule form is never a pass. |
| Output | Texts of KiCad are written as the JSON strings that KiCad wrote. File names are escaped. |
| Large functions | None. clang-tidy with the Safety-critical policy and Cppcheck give no finding for these files. |
| Assertions | The files have no `assert` at run time. The desktop exception for rule 5 applies. |
