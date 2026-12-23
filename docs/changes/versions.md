# Newer KiCad versions

## Added

- Added the board format of the KiCad 11 release candidate. Copperline can read and copy its boards, and refuses questions and edits. [Issue #76](https://github.com/Gopalzz-work/copperline/issues/76).
- `copperline upgrade` explains a project that a newer KiCad saved. It names the files, and offers to keep them or to go back to the last good revision. `--back --from <directory>` opens that revision with its own KiCad.
- Added a test that fails when code outside the KiCad adapter names a KiCad version or format.
- Added a weekly check: the newest KiCad release candidate saves the board fixtures, and Copperline reads them. It runs after this change is on `main`.

## Documents

| Question | Read |
| --- | --- |
| A newer KiCad saved my project. What can I do? | [A newer KiCad saved the project](../upgrade.md#a-newer-kicad-saved-the-project) |
| What does a new KiCad version need? | [A new KiCad version](../upgrade.md#a-new-kicad-version) |
| What works with a KiCad 11 board? | [Commands](../kicad-board-format.md#commands) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/versions.md) |

## Manual C review

Reviewed files: `upgrade_newer.c`, and the changes in `upgrade.c`, `upgrade.h`, `upgrade_record.c`, `upgrade_report.c`, `upgrade_cli.c`, `inspect.c`, `board_index.c`, `board_read.c` and `board_format.h`.

| Subject | Review result |
| --- | --- |
| Memory | No allocation. The first 1,024 bytes of a file go to the stack. The copy of the list of newer files is static, because it has more than 8 KiB. The engine has one thread. |
| Loops and recursion | No recursion. A header has at most five lists, and the search for `.git` visits at most 64 directories. Each other loop ends with its text or its list of files. |
| Integer safety | A format number has exactly eight digits, so it fits in `unsigned`. Other text gives 0, which is never newer. |
| Input from files | The reader compares names and copies values with their size. A longer value is cut, and a cut value is equal to no name or UUID. The version text goes to the report only if it is printable. File names go through the JSON writer. |
| No write | The new steps only read. The way back uses the private copy of the earlier way back. The test compares the bytes of both directories after each command. |
| Failure | A file that cannot be read has no header, and the later steps refuse it. The project directory is back in the report after each result of the way back. |
| Order of the checks | The list of files is now read before the search for KiCad, because the installer of a newer KiCad can remove the supported one. An open editor or an open transaction is thus reported before a missing KiCad. |
| Board index | The index reads the format number from the same first lists as the reader of the board. A format without `"index": false` has the same result as before. |
| Assertions | The files have no `assert`. The desktop exception for rule 5 applies. |

### Exceptions

`bugprone-easily-swappable-parameters` has a `NOLINT` comment at eight functions of `upgrade_newer.c` with two or more texts, for example a directory and a file name. `cppcoreguidelines-avoid-non-const-global-variables` has one at the static copy.

**Status:** pending human review.
