# Board index

## Added

- Added questions about a KiCad board to `copperline inspect`: a part, a pad, a net, a layer, an object by UUID, and lists in pages. An index in memory gives the answers. [Issue #54](https://github.com/Gopalzz-work/copperline/issues/54).
- Added the fuzz mode `board-index`.
- Added `.github/checks/board-speed.sh`, which measures the time to open a board and to answer a question.

## Documents

| Question | Read |
| --- | --- |
| How do I find a part, pad or net on a board? | [Questions about a board](../kicad-board-format.md#questions-about-a-board) |
| How do I use the index in C? | [The index in C](../kicad-board-format.md#the-index-in-c) |
| How fast is it? | [Speed](../kicad-board-format.md#speed) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/board_index.md) |

## Manual C review

Reviewed files: `board_index*.c`, `board_inspect*.c`, `board_json.c`, the changes in `board_workspace.c`, `board_report.c` and `board_cli.c`, and their headers.

| Subject | Review result |
| --- | --- |
| Memory | The index uses the one allocation of the board. `cp_board_index_build` first counts all records, then it checks that their arrays fit, and then it stores them. A store function checks its capacity again. If the space is too small, the result is `limit_exceeded`. |
| Alignment and object types | The start of the index memory is a multiple of 16 bytes, and each array starts at a multiple of 16 bytes. The memory comes from `malloc`, so it takes the type of the stored records. Each array keeps one record type until the next build. |
| Recursion and loops | A field reader calls the reader of its child list. The depth is fixed by the functions, not by the board. Each loop reads at least one token or visits a counted record. `cp_board_field_skip` counts the open lists and the bytes. |
| Integer safety | Offsets and record numbers use `uint32_t`. A board has at most 256 MiB, and each record needs at least two bytes of it, so no count can wrap. Sums of coordinates use `int64_t` and are limited to `int32_t`. |
| Update | The old records after a change move inside their arrays, and their offsets and record numbers change by the same amount. The tests compare the result with a new index, field by field. A change outside the known cases builds a new index. |
| Floating point | Angles, ratios and the boxes of rotated objects use `double` with `sin`, `cos`, `sqrt` and `ceil` from the C library. Results round to whole nanometres and are checked for the range before the conversion. |
| Text that is not a board | The index reader expects a board that `cp_board_read` accepted. For other text it stops with an error or gives an index without meaning, but it never reads or writes outside the text and its arrays. A record names only a range of points or primitives that this build stored. The fuzz mode `board-index` builds an index before the check of the reader, so it covers refused text. |
| Output | Texts from the board and the question are escaped in JSON and cut after 128 escaped bytes, at a character boundary. Each entry is measured before it is written. A page ends before an entry that does not fit in 3,000 or 16,000 bytes, and a first entry that does not fit has a short form. |
| Unmeasured copper | Copper without an outline is counted, also a pad or via with a counterbore. A later clearance check must refuse a complete result if this count is not 0. |
| Time | Each step is linear in the size of the board. Nets and net numbers use a hash table. A board can have names with the same hash, and then the time grows with the square of their number. |
