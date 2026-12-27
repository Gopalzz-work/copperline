# Newer KiCad versions

## Added

- Added the board format of the KiCad 11 release candidate. Copperline can read and copy its boards, and refuses questions and edits. [Issue #76](https://github.com/Gopalzz-work/copperline/issues/76).
- `copperline upgrade` explains a project that a newer KiCad saved. It names the files, and offers to keep them or to go back to the last good revision. `--back --from <directory>` opens that revision with its own KiCad.
- `copperline upgrade` checks the board of the project with the old and the new KiCad, and shows each finding that is new, resolved or changed. It names each check that did not show in both builds that it examined all its objects, and each check that the project ignores. A difference or an incomplete comparison needs a review, so this is the usual answer for a project with a board. The upgrade stops if the new KiCad cannot check the board or does not apply its custom rules.
- Added a test that fails when code outside the KiCad adapter names a KiCad version or format.
- Added a weekly check: the newest KiCad release candidate saves the board fixtures, and Copperline reads them. It runs after this change is on `main`.

## Documents

| Question | Read |
| --- | --- |
| A newer KiCad saved my project. What can I do? | [A newer KiCad saved the project](../upgrade.md#a-newer-kicad-saved-the-project) |
| What happens to my board in an upgrade? | [The board](../upgrade.md#the-board) |
| What does a new KiCad version need? | [A new KiCad version](../upgrade.md#a-new-kicad-version) |
| What works with a KiCad 11 board? | [Commands](../kicad-board-format.md#commands) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/versions.md) |

## Manual C review

Reviewed files: `upgrade_newer.c`, `upgrade_board.c`, `upgrade_libraries.c`, and the changes in `board_proof.c`, `board_proof.h`, `board_proof_project.c`, `check.c`, `check_verdict.c`, `command_storage.h`, `upgrade.c`, `upgrade.h`, `upgrade_record.c`, `upgrade_report.c`, `upgrade_cli.c`, `inspect.c`, `board_index.c`, `board_read.c` and `board_format.h`.

| Subject | Review result |
| --- | --- |
| Memory | No allocation. The first 1,024 bytes of a file go to the stack. Four objects are static, because they have more than 4 KiB: a copy of the list of newer files, two errors, and the error of `make_preview`. The arguments of the command are static too, because they are at the start of the longest call paths. The engine has one thread. |
| Loops and recursion | No recursion. A header has at most five lists, and the search for `.git` visits at most 64 directories. Each other loop ends with its text or its list of files. |
| Integer safety | A format number has exactly eight digits, so it fits in `unsigned`. Other text gives 0, which is never newer. |
| Input from files | The reader compares names and copies values with their size. A longer value is cut, and a cut value is equal to no name or UUID. The version text goes to the report only if it is printable. File names go through the JSON writer. |
| No write | The new steps only read. The way back uses the private copy of the earlier way back. The test compares the bytes of both directories after each command. |
| Failure | A file that cannot be read has no header, and the later steps refuse it. The project directory is back in the report after each result of the way back. |
| Old behaviour | The steps of a preview have the same order as before. Only a preview that stopped because of a file format or a missing KiCad looks for newer files, and the board of the project is examined before the answer `up_to_date`. Each other result and its report stay, also when an older board stops the upgrade before a newer one. A KiCad 10 board with a comment or another order of its first lists can now go with an upgrade. A newer library is reported before an older or malformed one, because the error of a library names no file. |
| Correction | The summaries of `--back` and `--adopt` could say that a supported KiCad is not tested, because only a preview looks for an untested KiCad. Now only a preview names one. |
| Board index | The index reads the format number from the same first lists as the reader of the board. Both use the last `version` before the first list that is not part of the header. A format without `"index": false` has the same result as before. |
| Board in an upgrade | The two board checks run before the comparison of the schematic, and they share its storage in `CpCommandStorage`. It is cleared between the two. Only a small result with fixed limits stays. It is in the report, so the digest of the preview has it. Each loop ends with a list of the board check. |
| Core and part | `upgrade.c` gets the board check as a function pointer, because the core must also link without the board commands. It is `NULL` there. This is an exception to rule 9 of the Power of Ten. It has one possible target. The stack check does not follow a pointer, so this path was added by hand with the call graph: 28,016 bytes with GCC 13.3.0 and `-O3`, below the limit of 32,768. |
| Severity | The board check does not compare the severity, because the project sets it. The default of a check without a setting can change with KiCad, so the upgrade compares the severity of each pair. It also compares if a weaker rule hides the finding. |
| Incomplete comparison | `board_proof.c` gives each check an extent (`CpProofExtent`): what the report shows about the examined objects. It is separate from the state, because a finding can hide an object that was left out. The list has the checks of all three reports of a board, so a new check that only a stricter report has is in it too. The upgrade reads the extent of each check in both builds. Only three values are complete, and a value or a check that the code does not know is a gap. The codes of the board check only explain a gap, except three codes about texts that no check shows. The code of a gap that no check explains (`cp_proof_explained`) also makes the comparison incomplete. The states and the verdict of `check board` did not change. |
| Summary | It has the differences between the two builds first, and then the equal gaps, because almost each board has the same ones. If it is too long, it first has fewer names, then only the numbers, and then only the statement if the two builds give different results. This statement and the sentences about reviews are never left out. `unit_upgrade` tests the longest forms of all sentences together. |
| Ignored checks | Only an explicit `ignore` in the project file is a decision of a person. A check that KiCad ignores by default is a gap. |
| Libraries | `upgrade_libraries.c` reads the library tables, but it only tests if a footprint file can be opened. It keeps at most 64 names. More names, a name that it cannot read completely, or a table that it cannot read, are a gap. Its table and an error are static. Each loop ends with the table, the list or the board. |
| Trial with KiCad 11.0.0-rc1 | On 2026-12-23, `kicad-cli` of the candidate saved all sheets, one child sheet, a footprint library and a symbol library of a test project. Each case gave the explanation, and the offered way back worked. These files are not in the repository. |
| Trial with two builds | On 2026-12-23, KiCad 10.0.8 and 10.0.9 checked the same board with three custom rules. Both found each planted violation, and the upgrade had no difference. |
| Assertions | The files have no `assert`. The desktop exception for rule 5 applies. |

### Exceptions

`bugprone-easily-swappable-parameters` has a `NOLINT` comment at functions of `upgrade_newer.c` with two or more texts, for example a directory and a file name. `cppcoreguidelines-avoid-non-const-global-variables` has one at each static object.

**Status:** pending human review.
