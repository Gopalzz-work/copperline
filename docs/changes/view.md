# Board pictures

## Added

- Added `copperline inspect view`. It draws a KiCad 10 board, a part, a net, an area or the objects of a finding as a PNG picture with names and rulers, and gives the same facts as text. The same board and request give the same picture. It needs no KiCad installation. [Issue #59](https://github.com/Gopalzz-work/copperline/issues/59).
- Added the fuzz mode `view`.
- The text for `--area` gives how much of the area the copper of each filled zone covers, for each layer and in 4 x 4 cells.

## Changed

- For a crop, the text has only the board outline near the area and the box of the complete outline. A part without a pin on the picture is only in a list. A part without a pin on the shown layers has no name on the picture. The [exercise with new agents](../agent-exercise.md) showed that these lines were not necessary.

## Documents

| Question | Read |
| --- | --- |
| How do I get a picture of a board, with the same facts as text? | [Board pictures](../board-pictures.md) |
| Can a new agent finish a task with only the guide? | [Exercise with new agents](../agent-exercise.md) |
| Which corrected defects have a test? | [Regression properties](../agents/regression-properties/view.md) |

## Manual C review

Reviewed files: `png_write.c`, `view_board.c`, `view_canvas.c`, `view_cli.c`, `view_cover.c`, `view_draw.c`, `view_facts.c`, `view_frame.c`, `view_label.c`, `view_names.c`, `view_object.c`, `view_report.c`, `view_ring.c`, `view_say.c`, `view_scene.c`, `view_text.c`, `view_touch.c` and their headers.

| Subject | Finding |
| --- | --- |
| Stack | `inspect view` uses less than 12,000 bytes on its deepest path (GCC 13.3.0, `-O3`, `stack-use.sh`). Its result and board information are static. |
| Memory | No allocation. One static picture of 16,542,376 bytes on Linux x64, below the 16 MiB limit for a separate object. A new part of `CpView` must fit in the 234,840 bytes that remain, or go to the shared command storage. A picture is at most 1,280 × 1,280 pixels, and a PNG file at most 3 MiB. |
| Integer safety | Positions are 64-bit differences of 32-bit nanometres. The frame changes them to 1/64 pixel and limits them before the conversion to 32 bits. The box around the outline does not use shapes without points, because their box has the limits of 32 bits in reverse. |
| Floating point | Only the points of arcs, curves and rotated pads, and lengths, use binary64. Each statement has one multiplication or division, so a compiler in ISO C mode cannot join it with an addition. GCC in GNU mode can: keep `C_EXTENSIONS OFF`. `view_cover.c` also calculates areas with binary64 in the same way, from differences to the corner of the area. The square root for lengths in the drawing is Copperline code. `view_touch.c` uses `sqrt` and `fabs` of the C library, which IEEE 754 defines exactly. The view files use no other function of the C mathematics library, because its results can differ between systems. They get the points of turned pads from `cp_board_rotate`, which uses `sin` and `cos`: a difference of 1 nm is possible there. |
| Loops | Each loop has a bound from the board index, the canvas or a constant. `CP_CANVAS_MAX_WORK` limits the total work of one picture. The points of the filled copper in the text, shapes outside the picture, the short lines of an arc and the search for removed copper in the text also count. The search for the ring of a pad or via uses marks for the tracks in 0.5 mm squares and lists of the pads and vias in 2 mm squares, so it does not compare each via with each other via. |
| Output | A picture goes to a new file. An existing file is refused. A file that is not complete is removed. The size is compared after the write, not the content. An interrupted program can leave a part of a new file. |
| Text from a board | `view_say.c` writes `?` for bytes that are not valid UTF-8, for control characters and for marks that change the direction of a text. A name with a letter that has no shape is not drawn and counts as missing. |
| Suppressions | None. |
| Evidence | `unit_view` reads each PNG with a separate decoder and compares areas with calculated values. `unit_view_board` writes small boards and has a test for each problem that the three independent reviews found. About 90 errors were put into the code, one at a time, to check the tests. `installed_view` compares the picture hashes on each platform. |
