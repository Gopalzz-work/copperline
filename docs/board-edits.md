# Board edits

Copperline changes a KiCad 10 board with a batch of edits. A batch changes all its objects or none. [The command](#the-command) makes a preview, a person applies it, and `copperline tx` can undo it. The other sections are for people who write tools on the engine and for reviewers. The interface is in [`board_batch.h`](../engine/src/board_batch.h).

| Question | Section |
| --- | --- |
| How do I change a board from the command line or with an agent? | [The command](#the-command) |
| What happens between a request and the changed board? | [Steps](#steps) |
| How does the result get into the board file? | [Save to the project](#save-to-the-project) |
| Which objects can I change, and how? | [Edits](#edits) |
| Which changes does Copperline refuse? | [Refusals](#refusals) |
| How are locked objects protected? | [Locks and groups](#locks-and-groups) |
| What happens to nets and fields when a footprint is replaced? | [Replace a footprint](#replace-a-footprint) |
| Where do the results differ from KiCad? | [Differences from KiCad](#differences-from-kicad) |
| How do I test it with the window of KiCad? | [Test with the window of KiCad](#test-with-the-window-of-kicad) |
| What is not possible yet? | [Open points](#open-points) |

## The command

```sh
copperline inspect amp/amp.kicad_pcb
copperline eval amp/amp.kicad_pcb --base fnv1a64:0123456789abcdef --edits edits.json
copperline eval amp --apply <digest>
copperline eval amp/amp.kicad_pcb --compare amp.copperline-preview
```

1. `inspect` gives the `hash` of the board and the UUIDs of its objects.
2. `eval` with the board, its hash and the edits makes a [preview](#save-to-the-project). The project does not change. For a small batch, use `--edit '<one edit>'` up to 16 times instead of `--edits`. One `--edit` has at most 65,536 bytes, and Windows permits less for a command line. `--preview <new-directory>` selects another place for the preview. Do not use the directory of another project, because the preview would then be one of its files.
3. `eval` with the project and the `digest` applies the preview. If you used `--preview`, give it here too.
4. `--compare` names the objects that somebody else changed since the preview.

The board must have the name of its project. The preview needs a supported KiCad installation, because the record of the preview has its version. If the project has a `copperline-toolchain.json`, it must be the KiCad of that file, unless `KICAD_CLI` selects another one. KiCad does not run on the board.

The MCP server has the tools `edit_board` and `compare_board`. They give the same reports, but `edit_board` always needs a `preview` directory. The root of the server must contain the directory of the project and a place next to it, because a preview cannot be in the project. No tool applies a preview.

### The file with the edits

The file has a list of JSON objects. An object can also be alone:

```json
[
  {"edit": "move", "uuid": "c0b0a1d0-0000-4000-8000-00000000007a", "by_nm": [1000000, 0]},
  {"edit": "create", "type": "via", "points_nm": [[150000000, 100000000]], "size_nm": 600000, "drill_nm": 300000, "net": "GND"},
  {"edit": "set_limit", "limit": "min_clearance", "value_nm": 150000}
]
```

Lengths are whole nanometres, and y goes down. Angles are degrees with at most 10 decimals, counterclockwise. A point is `[x, y]`. A member that the edit does not have is an error, so no part of a request is ignored.

| `edit` | Members |
| --- | --- |
| `move` | `uuid`, and `by_nm` or `to_nm` |
| `rotate` | `uuid`, and `by_deg` or `to_deg`. Optional: `center_nm` |
| `flip` | `uuid`. Optional: `center_nm` |
| `lock`, `unlock`, `delete`, `hide`, `show` | `uuid` |
| `set_text` | `uuid`, `text` |
| `set_layer` | `uuid`, `layer` |
| `set_net` | `uuid`, `net` |
| `set_width` | `uuid`, `width_nm` |
| `set_via` | `uuid`, `size_nm`, `drill_nm` |
| `set_points` | `uuid`, `points_nm` |
| `replace_footprint` | `uuid`, `library` as `Library:Name` |
| `set_limit` | `limit` with the name that KiCad writes, `value_nm` |
| `create` | `type` and the members of the next table. Optional: `uuid` |

| `type` | Members | Optional |
| --- | --- | --- |
| `segment`, `arc`, `gr_line`, `gr_arc` | `points_nm`, `layer`, `width_nm` | `net` |
| `gr_rect`, `gr_circle`, `gr_poly` | `points_nm`, `layer`, `width_nm` | `net`, `filled` |
| `gr_text` | `points_nm` with one point, `layer`, `width_nm` of the lines, `size_nm`, `text` | `angle_deg` |
| `via` | `points_nm` with one point, `size_nm`, `drill_nm` | `net`, `layer` and `last_layer`, `micro` |
| `zone` | `points_nm`, `layer`, `net` | `last_layer`, `name`, `clearance_nm` (500000), `min_thickness_nm` (250000), `thermal_gap_nm` (500000), `thermal_bridge_nm` (500000), `priority` (0) |
| `rule_area` | `points_nm`, `layer`, `forbid` with `tracks`, `vias`, `pads`, `copper` or `footprints` | `last_layer`, `name` |

An arc has three points: start, a point on the arc, and end. A circle has its center and a point on it. A rectangle has two opposite corners. The numbers in parentheses are used if the member is absent.

`replace_footprint` looks for the library in the `fp-lib-table` of the project first, and then in the KiCad installation. A library of the project must be in the directory of the project, with `${KIPRJMOD}/` in the table. It must have the type `KiCad` and be enabled. Copperline does not read the library table of the user, because its paths are outside the project.

### The report

`counts` has the numbers of created, changed and deleted objects. `changes` has the first of them, and `report.json` in the preview has all. After an error, `failed_edit` is the number of the edit from 0. It is absent if the list itself is wrong. The error of an unknown edit or a missing member names the possible ones.

## Steps

1. **Preview.** `cp_board_batch_plan` gets the edits and the revision of the board that the caller has seen. It calculates the new text of each object. The board does not change. The result lists each created, changed and deleted object with its UUID and its bytes before and after. It also has the revision of the board after the batch.
2. **Apply.** `cp_board_batch_apply` compares the board with the revision of the preview. It then replaces the bytes of the listed objects, compares the result with the preview, and reads the complete board again with the rules of the KiCad format. If a step fails, the old bytes return.
3. **Undo.** `cp_board_batch_undo` returns to the exact bytes from before the batch. It refuses a board that changed after the batch.

Later edits of a batch see the results of earlier edits. All bytes outside the listed objects stay the same, with their line endings. New text uses the line endings of the file.

If the board changed after the preview, the batch is refused with `board_changed`. Keep a `CpBoardDigest` with the preview. `cp_board_digest_compare` then names the objects that were created, changed or deleted by someone else. It lists up to 32 objects and counts all. A digest knows at most 65,536 objects. On a larger board `complete` is false: each named change is correct, but there can be more changes. Other line endings, another space between two tokens and comments are not a change of an object, because KiCad can write them in another way when it saves. For the same reason, another order of the pads, graphics, zones, points, groups and fields of a footprint is not a change. The order counts for fields with one name and for groups with one object, because KiCad then uses the last one. It also counts for the groups and fields after the first 512 names of fields and members of groups. On the board itself, the order is never a change. So the difference does not name an exchange of two groups of the board with one object, or of two properties of the board with one name. KiCad does not write such a board, but another program can. The difference also does not name an exchange of two objects, or of two parts of a footprint, with one UUID. KiCad keeps such a repeated UUID when it saves.

The same edits of the same board give the same bytes. The UUID of a new object comes from the revision and the number of the edit, unless the caller gives one.

`refill_needed` is true when filled zones are on the board and a change can affect them. Fill the zones in KiCad before a check or an export.

## Save to the project

The interface is in [`board_batch_save.h`](../engine/src/board_batch_save.h).

1. **Preview.** `cp_board_save_preview` writes the complete project with the changed board to `<project>.copperline-preview`, next to the project. The project does not change. KiCad can open the preview. `report.json` lists each changed object with its type before and after, and the number of its first and last edit. The report also has a hash of the checkpoints, so the same edit has another digest while the checkpoint of its earlier apply is there. `digest` confirms exactly this preview.
2. **Apply.** `copperline eval <project> --apply <digest>` or `cp_eval_run` applies the preview. The board file and the project file change together in one [transaction](transactions.md). An interruption leaves the old files, or files that `copperline tx` puts back.
3. **Undo.** `copperline tx <project>` lists the checkpoint and puts the old bytes back after a confirmation.

A caller in C can add one record that belongs to the board, such as [`<board>.routes.json`](local-router.md#the-record). It is in the same preview, digest and transaction as the board. `record` in `report.json` has its name. A preview without a record has no such member. `invalid_record` means that its name or its size is wrong. Copperline does not examine its content. `record_changed` means that the file is not the one that the caller read. On Windows, a file whose name has other letter cases, for example `P.routes.json` for the board `p.kicad_pcb`, also gives `record_changed`. The record counts as one of the 256 files of a project.

The state is `needs_review` if `refill_needed` is true, and else `ready_for_confirmation`.

The preview is refused if a file on the disk is not the file that the batch was made for:

| Reason | Cause |
| --- | --- |
| `board_changed`, `project_changed` | The board file or the project file has other bytes than those that the batch got. |
| `source_changed` | A file changed while Copperline copied the project. |
| `board_not_found` | The project has no board with the name of the project. Copperline saves only this board. |
| `board_too_large` | The board has more than 128 MiB (134,217,728 bytes), before or after the edits. The other commands that copy a project (`copperline eval` of a sheet edit or a proposal, `roundtrip`, `relayout`, `generate handoff` and an upgrade) keep the limit of 16 MiB for each file, also for a board. All but `generate handoff` permit 64 MiB for all files, with the boards. |
| `limit_exceeded` | The boards of the project have more than 128 MiB together, the other files more than 64 MiB, one of them more than 16 MiB, or another limit of the project files. Or [the search for installations](inspect-cli.md#commands-that-need-the-complete-search) reached a limit, also with `KICAD_CLI`. |
| `unreadable_directory` | On Windows, a standard directory of KiCad cannot be read, so not all libraries are known. |
| `batch_not_applied`, `no_change` | The board in memory is not the result of the batch, or the batch changes nothing. |
| `transaction_pending` | An earlier change of the project was interrupted. |
| `transaction_busy` | Another Copperline command changes the project now. Try again when it is complete. |
| `temporary_in_project`, `invalid_preview` | The directory for temporary files is in the project, or the preview would be in the project, in the [libraries of an installed KiCad](inspect-cli.md#commands-that-need-the-complete-search) or in another preview. |
| `preview_in_use`, `preview_exists` | The earlier preview was changed or is open in KiCad, or the named directory exists. |

Copperline writes the new preview only after the checks of the files. A refusal before that keeps the earlier preview. A failure after it (`source_changed`, `limit_exceeded` or `write_failed`) leaves no preview.

The apply has the refusals of [`eval`](edits.md#what-can-be-refused-at-the-apply). If a file changed after the preview, the reason is `stale_preview` and no byte changes. `cp_board_save_difference` then names the objects that somebody else created, changed or deleted, but not the changes of the preview. It compares the board file with the board that the preview started from, or, after an apply, with the board of the preview. The newest [checkpoint](transactions.md) of the preview tells which one: an apply or its undo. If you deleted that checkpoint, or if the changes came back in another way after the undo, it also names the changes of the preview. If a checkpoint is damaged and no newer one is that of the preview, the reason is `damaged_transaction`. After an undo that left some files, it is `undo_incomplete`.

Copperline and KiCad can save the same board in turns. Close the board in KiCad before an apply, because KiCad keeps the old board in its window. An apply is refused with `project_open` while KiCad has its lock file.

## Edits

Lengths are whole nanometres. Angles are whole units of 10<sup>-10</sup> degrees, counterclockwise. A rotation is at most one turn.

| Edit | Objects |
| --- | --- |
| Move by a distance or to a point | All objects with a position or points, except groups and tuning patterns. In a footprint: texts, fields, graphics, zones, dimensions, tables, images, barcodes and points, but not pads. Graphics, zones, dimensions, tables and text boxes in a footprint move only by a distance. |
| Rotate around the object or a center | As for a move, but not tables, images and dimensions. An absolute angle is for footprints, texts and barcodes. |
| Flip to the other side | As for a rotation, but not barcodes, targets, points or parts of a footprint |
| Lock, unlock | All objects with a lock in KiCad. Pads, targets and points have none. |
| Delete | All objects, except groups and tuning patterns. In a footprint: the same parts as for a move, but not fields. |
| Set the text | Texts, text boxes and fields |
| Hide, show | Fields of a footprint |
| Set the layer | Tracks, arcs, zones, graphics and texts. A track or zone needs a copper layer. A text stays on its side. A graphic that leaves the copper has no net. |
| Set the net | Tracks, arcs, vias and zones, but not rule areas and not zones without a copper layer. The net must be on the board already. |
| Set the width | Tracks, arcs and the lines of graphics. Only the line of a filled area can have the width 0. |
| Set diameter and hole | Vias without a pad stack |
| Set the points | Tracks, arcs, graphics and the outline of a zone with one outline, but not Bezier curves, and not polygons in a footprint |
| Create | Track, arc, via, zone, rule area, line, rectangle, circle, arc, polygon and text |
| Replace the library footprint | Footprints |
| Set a board limit | 3 limits of the board setup and 14 rules of the project file |

A zone with a new layer, net or outline loses its copper, because the old copper is wrong. A moved or flipped zone keeps its copper with the zone.

A rectangle or text box that turns by an angle between two axes gets corner points, as in KiCad. A rectangle becomes a polygon, or a line if it has no width or no height. The line is 0.1 mm wide if the width was 0 or less, because KiCad gives each such line this width when it saves.

The time of a batch grows with the size of the board and the number of edits. An edit of a part of a footprint also reads the complete footprint, so many such edits of one very large footprint take more time.

The project file has most limits, for example `min_clearance`. A batch with such a limit also gets the text of the project file and returns its new text. All other bytes of the project file stay the same.

## Refusals

The error names the reason, and `failed_edit` the number of the edit.

| Reason | Meaning |
| --- | --- |
| `edits_file`, `edits_json` | The file with the edits cannot be read, or its text is not a list of JSON objects. |
| `edit_member`, `edit_value` | The edit has a member too many or too few, or a member with a wrong value. |
| `library_not_found`, `footprint_not_found`, `library_unsupported`, `library_table` | There is no such library or footprint, the library is disabled, has another type or is at a place that Copperline does not read, or a library table is damaged. |
| `board_changed` | The board is not the board of the preview. |
| `board_read_only` | Copperline can only read this board format or generator version. |
| `object_not_found`, `object_ambiguous` | No object, or more than one object, has the UUID. This is also for the UUID of a group that names the object, and for a footprint that has a part with its own UUID. |
| `object_missing` | The edit has no UUID of an object. |
| `center_missing` | The object has no position to turn around. Give a center. |
| `object_locked`, `object_in_pattern` | See [Locks and groups](#locks-and-groups). `conflict` names the object that prevents the edit. |
| `edit_unsupported` | The object does not have this edit, or it is a part of a part, for example a cell of a table. |
| `object_incomplete` | The object does not have the items that KiCad writes for its type. |
| `outside_range` | A coordinate would be more than 2147 mm from the origin, or a length of a new object is too large. |
| `net_not_found`, `layer_not_found`, `layer_not_copper` | The board does not have the net or layer, or the object needs a copper layer. |
| `project_missing`, `rules_missing` | The limit is in the project file, and the batch did not get that file, or the file has no place for the rules. |
| `invalid_batch` | The batch has no edit or more than 16,384 edits. |
| `invalid_…` | A value is not possible, for example `invalid_via` for a hole as large as the via, `invalid_angle` for more than one turn, `invalid_points` for an arc whose points are on one line or for equal neighbours in an outline, or `invalid_limit` for a rule that KiCad would replace with its default. |
| `invalid_footprint`, `footprint_format`, `pad_missing`, `pad_net_unclear` | See [Replace a footprint](#replace-a-footprint). |
| `limit_exceeded` | The batch needs more memory, the board has more names or groups than a limit of Copperline, or an object is in more than 31 nested groups. Use smaller batches. Groups that become empty count as changes. |
| `batch_not_planned`, `batch_not_applied` | Apply got a batch without a complete preview, or undo got a batch that is not applied. |
| `edit_invalid`, `result_mismatch` | The result was not a correct board or not equal to its preview. The old bytes are back, so the board is as before the batch. This is an error in Copperline. |
| `undo_failed` | The old bytes are not back. Do not save the board in memory. |

These objects have more limits:

- A footprint with an image, dimension or table can move, but not turn or flip.
- A via or a pad with a pad stack, or with a drill or machining from one side, cannot flip.
- An object on a user layer that belongs to one side cannot flip, because the board does not name the opposite layer.

## Locks and groups

A locked object does not change. Unlock it in the same batch if the change is intended. The lock of a group also protects its members, and the members of groups in it. This is also true for a group in a footprint. If two groups name an object, the last one in the file has it, as in KiCad. If a group has the UUID of another group or of a footprint, an edit of its members is refused.

Unlock the group before its members. The edit is refused while the group is locked, because a member would stay protected. KiCad also writes a lock on each member of a locked group, except footprints, pads, targets and points, when it saves. After such a save, unlock these members too.

A footprint with a locked text, graphic, zone or group cannot be replaced or deleted, because this would remove the locked part. A locked field prevents only the deletion, because it stays in a replaced footprint.

A member of a tuning pattern does not change, except that you can lock and unlock it. KiCad would draw the pattern again over the edit.

A deleted object leaves its groups at the end of the batch. A group without members is deleted too. In a footprint, both occur immediately after the deletion, so a later edit of the batch cannot use such a group. The other members keep their lines in the file.

## Replace a footprint

The edit gets the text of a `.kicad_mod` file and its library name.

- These items stay from the board: position, angle, side, UUID, lock, schematic links, component classes, units of the symbol, variants, fields with their text and place, own clearances, and the marks for "do not populate", the parts list, the position files and "not in schematic".
- These items come from the library: pads, graphics, models, description and keywords. A clearance or zone connection of the library is used only if the footprint on the board has none of its own.
- Schematic links, component classes, units and variants of the library are never used. A library that KiCad exported from another board can have them. The nets and locks of library parts are not used, because KiCad writes none in a library.
- A new pad gets the net, the pin name and the pin type of the old pads with the same number. The edit is refused with `pad_net_unclear` if these old pads have different nets. It is refused with `pad_missing` if an old pad with a net has no new pad with its number. A pad without a number gets no net, so an old pad with a net but no number also gives `pad_missing`.
- A layer list of a library zone gets the layers of the board, for example for `*.Cu`. It loses the layers that the board does not have, with their copper. A pad stack loses such layers too. A zone without a layer is not used, and leaves its group. The edit is refused if the group would then be empty.
- A pad that names no copper layer loses its number, as in KiCad. The layers of a pad get the form that KiCad writes, for example `*.Cu` for each plated hole.
- Copperline writes older lists in the form that KiCad 10 saves, for example `solder_paste_ratio`.

A library file can come from any source, so Copperline checks it first. It must be exactly one footprint in the file format of the board, in the form that KiCad 10 or its libraries use:

- Each list must be one that KiCad writes at this place, with the correct number and type of values. The lists must have the order of KiCad, because KiCad stops with an error at some other orders.
- All lists that KiCad always writes must be there, and none more often than KiCad permits.
- Texts must have quotes, and layers must be names that KiCad knows.
- Shapes must be possible. For example, the middle point of an arc must be near its real middle, a hole must fit its type, a table must have all its cells, a dimension must not be on copper, and a graphic with a mask opening must be on the outer copper and mask of one side. A text box or table cell with letters at an angle between two axes must have four points, because KiCad stops with an error if it has two corners.
- Of an image, Copperline checks only the start and the characters of the data. KiCad cannot open a board with a damaged image, and this check does not find each one.
- A footprint can have at most 512 fields. Each field needs a name. If two fields have the same name, only the last one is used, as in KiCad.

Other files are refused with `invalid_footprint` or `footprint_format`. The text of the error has the line. Save the footprint in KiCad 10 if it has an older or different form. A field of the board that does not have the form of KiCad is refused with `object_incomplete`.

KiCad can still correct a value that has the correct form but no sense, for example letters with a height of 1000 mm, a corner radius of 0, or a model without a name.

During the development, a script replaced a small footprint with each of the 15,472 footprints of the KiCad 10.0.9 libraries, at random angles and on both sides. KiCad saved the results without a change, except for 1 nm at angles between two axes and the next section. One footprint, `Smolhaj_Scale_0.1`, has dimensions and is refused if it must turn.

## Differences from KiCad

KiCad 10.0.9 saves each result again without a change of the edited objects. The tests check this with `kicad-cli pcb upgrade --force`. These points are different or need care:

- **Turn by an angle between two axes.** KiCad calculates relative coordinates again when it saves. They can differ by 1 nm. This is also true when only a part of such a footprint moves. A text box is a larger exception: if its letters are parallel to an axis of the board, but its footprint is not, KiCad changes the size of the box at each save. KiCad does the same with its own boards.
- **Flip of a via.** Copperline exchanges the tenting, covering and plugging of the two sides. KiCad leaves them on the old sides.
- **Flip of a zone.** Copperline mirrors the copper with the zone. KiCad removes it. `refill_needed` is true.
- **Letters of an outline font.** KiCad stores their shapes in a cache. Copperline keeps the cache only when a text moves without a turn. All other edits of the text or of its footprint that can change the letters remove it: a turn, a flip, a new text, layer or line width, and the texts of a library. KiCad makes the cache again when it saves. It can also start the outline of a letter at another point then, with corners that differ by a few nanometres.
- **Text variables.** Copperline does not calculate a variable such as `${REFERENCE}`. If an edit changes the value that another text shows, for example a new field text or a replaced footprint, KiCad draws the letters of that text again when it saves.
- **Middle of an arc.** KiCad moves a graphic arc to the wrong side when its middle point is near an end. Copperline writes the real middle of such an arc. The arc is the same. A track arc keeps its point.
- **Zone connections of a via.** A flip exchanges the layers in `zone_layer_connections`. KiCad keeps the old names until the next fill.
- **Flat arcs.** An arc with a radius of 2000 mm or more is refused. KiCad would change it to a line.
- **Equal graphics.** KiCad removes a graphic or text of the board when it saves, if an equal one is at the same place. The net, the mask opening, the color, the lock and the knockout can be different. Do not put two such graphics at one place.
- **Nets.** When KiCad saves, it can give a track, a via or a graphic on copper the net of the copper that it touches.
- **Files in a footprint.** KiCad moves the data of a file in a replaced footprint to the list of files of the board when it saves. The name of the file stays in the footprint. If the footprint brings a font that the computer does not have, save the board in KiCad two times before a check or an export. Before that, KiCad draws the letters with another font.
- **Order of parts.** KiCad can write the parts of a footprint, properties and teardrops in another order when it saves.
- **First corner.** A flipped rectangle or polygon can start at another corner. KiCad also exchanges the corners of a rectangle that is wider or higher than 2147 mm when it saves. The shape is the same.

## Test with the window of KiCad

The automatic test uses `kicad-cli`. This test uses the window of the board editor, as a person does. It is not part of the automatic tests.

**Result on Linux:** passed on 2026-12-23 with KiCad 10.0.9 and the board `all-objects.kicad_pcb`, in three turns with a virtual screen. No edit of Copperline or KiCad was lost. Before each correct edit KiCad was closed. The test found one defect: after a save with other line endings, the difference named all objects. It is corrected.

**Windows and macOS:** not tested. Do these steps:

1. Make a project directory `amp` with `amp.kicad_pro`, `amp.kicad_sch` and a copy of [`all-objects.kicad_pcb`](../fixtures/boards/kicad-10/current/all-objects.kicad_pcb) as `amp.kicad_pcb`. Open the board in KiCad, move one object, save, and close KiCad. This save also removes the text variable `PROJECT_TEXT` of the board, because the project does not have it.
2. Write this text in `edits.json`:

   ```json
   [
     {"edit": "create", "type": "gr_text", "uuid": "dddddddd-0000-4000-8000-000000000001", "points_nm": [[150000000, 150000000]], "layer": "F.SilkS", "width_nm": 150000, "size_nm": 1000000, "text": "first note"},
     {"edit": "create", "type": "segment", "uuid": "dddddddd-0000-4000-8000-000000000002", "points_nm": [[150000000, 160000000], [155000000, 160000000]], "layer": "F.Cu", "width_nm": 250000, "net": "GND"},
     {"edit": "create", "type": "segment", "uuid": "dddddddd-0000-4000-8000-000000000003", "points_nm": [[150000000, 170000000], [155000000, 170000000]], "layer": "F.Cu", "width_nm": 250000, "net": "GND"}
   ]
   ```

3. Run `copperline inspect amp/amp.kicad_pcb` for the `hash` of the board, and `copperline eval amp/amp.kicad_pcb --base <hash> --edits edits.json` for the `digest`. Then run `copperline eval amp --apply <digest>`.
4. Open the board in KiCad. Make sure that the note and the two tracks are there. Move the note, lock the track at y = 160 mm, and save. Do not close KiCad.
5. Run `copperline eval amp/amp.kicad_pcb --compare amp.copperline-preview`. `changes` must have the note and the track, and no object that you did not change.
6. Write `[{"edit": "move", "uuid": "dddddddd-0000-4000-8000-000000000003", "by_nm": [0, 1000000]}]` in `edits.json` and do step 3 again. The apply must be refused, because KiCad has the board open.
7. Close KiCad and do step 3 again. The apply must succeed. The same edit with the UUID of the locked track must be refused with `object_locked`.
8. Open the board in KiCad again. Your changes and the moved track must be there. Delete that track, draw a new horizontal track without a bend, save and close. Do step 5 again. It must have only these two tracks. A track with a bend has two or more segments.

Report the system, the KiCad version and the output of each step in [issue #62](https://github.com/Gopalzz-work/copperline/issues/62).

## Open points

These parts of [issue #62](https://github.com/Gopalzz-work/copperline/issues/62) wait for other tickets:

| Part | Waits for |
| --- | --- |
| Saves in turns with the window of the KiCad board editor on Windows and macOS (criteria C8 and L9). Linux is [tested](#test-with-the-window-of-kicad). | A person with these systems |
| Only the tasks that a change affects open again (criterion L12) | Layout obligations (#56) and the command ticket (#60) |
| Measurements in each reply | Copper geometry (#58) |
| A conflict of space, for example a part that would overlap a locked part | Placement (#65) |
