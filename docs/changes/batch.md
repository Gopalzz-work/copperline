# Board edits

## Added

- Added batches of board edits to the engine: move, rotate, flip, lock, delete, replace a footprint, change texts, layers, nets, widths and points, create tracks, vias, zones and graphics, and set board limits. A batch has a preview, changes all objects or none, and can be undone to the exact bytes. It works on a board in memory and has no command yet. [Issue #62](https://github.com/Gopalzz-work/copperline/issues/62).
- Added the fuzz mode `batch`.

## Documents

| Question | Read |
| --- | --- |
| Which edits are possible, and what is refused? | [Board edits](../board-edits.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/batch.md) |

## Manual C review

Reviewed files: `board_batch*.c`, `board_object*.c`, `board_copy.c` and their headers.

| Subject | Review result |
| --- | --- |
| Memory | The new files allocate no memory. The caller gives the text memory of a batch. `CpBoardBatch`, `CpBoardDigest` and `CpObjectLayers` are large and need static storage. The header says so. |
| Loops and recursion | No recursion. Each walk through a text has a step limit of its length. An object can be in at most 31 nested groups. Deeper groups are refused with `limit_exceeded`. The groups of one footprint are read once for each level, so at most 32 times. The heap sorts of the changes, the keys and the UUIDs of a library footprint have the limits of 16,384 edits, 65,536 keys and the length of the text. The list of groups is read a fixed number of times for each batch, and at most 32 times when groups become empty. Each group is also read once for its lock, and once more after each edit of its own lock. |
| Integer safety | Coordinates are 32-bit nanometres. Sums use 64 bits and `cp_object_add_nm` checks the range of KiCad. Angles are 64-bit units of 10<sup>-10</sup> degrees. An edit has at most one turn, and the board less than one million degrees. |
| Buffers | All output goes through `CpText`, which sets `failed` when the memory is full. A batch with a failed text is refused. `unit_board_batch` plans one batch with each seventh memory size up to the necessary size, and `unit_board_object` repeats each edit with one byte too few. |
| Moves in one buffer | `drop_copper`, `add_returns` and `move_bytes` move bytes in the buffer that they read. The first moves only to the front and the second only from the end. `move_bytes` selects the direction. |
| Floating point | Only a rotation by an angle between two axes, the test for a flat arc and the middle of an arc use `double`. A rotation uses the rounding of KiCad. |
| Failure recovery | Apply compares the hash of the result with the preview and reads the board with the grammar. On a failure it exchanges the bytes back and compares the hash again. `undo_failed` tells the caller not to save. |
| Library footprints | `board_object_schema.c` checks a library text before the other files use it, because no reader of the engine has checked it. It has one rule for each list that KiCad 10 writes in a footprint, and refuses all other lists. The check reads the text once, and tables, dimensions, images, arcs and stacks once more. It has a fixed stack of 12 levels. `board_object_library.c` then changes the older lists of the KiCad libraries. |
| Assertions | The files have no `assert`. The desktop exception for rule 5 applies. |

### Exceptions

`bugprone-easily-swappable-parameters` has a `NOLINTNEXTLINE` comment at 15 functions, for example a heap `sift(items, root, count)`. They are internal, except `cp_object_child`, whose object type and number are different kinds of values. The tests use each function with values that would fail after an exchange.

**Status:** pending human review.
