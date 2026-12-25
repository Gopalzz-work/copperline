# Board reader

## Added

- Added a lossless reader for KiCad 10 board files to `copperline inspect` and `copperline roundtrip`, with byte-exact copies and one track-width edit. The board format is data in `profiles/kicad-10-board.json`, so another KiCad board format is a new data file. It can be read-only until its edits are tested. [Issue #53](https://github.com/Gopalzz-work/copperline/issues/53).
- Added the fuzz mode `board`. The shared modes are in the [inspection reference](../inspect-cli.md).

## Corrected

- A copy of a board with a long name works on Windows, if the path of the copy has at most 237 characters. The private directory and its file have short names. The errors `staging_exists` and `cleanup_failed` name the private directory that stays.
- If a board command cannot remove its private directory or its preview, the error has the full path of the directory. A later error also has it.
- A change of a board record, for example `<board>.obligations.jsonl`, does not make a finding of the schematic check new.

## Documents

| Question | Read |
| --- | --- |
| How do I read, copy or edit a KiCad board file? | [KiCad board format](../kicad-board-format.md#commands) |
| How do I add a KiCad board format to Copperline? | [Add a KiCad version](../kicad-board-format.md#add-a-kicad-version) |
| Which C rules have an exception? | [Manual review](../manual-review-c11.md#board-reader-ticket-53) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/board.md) |
