# KiCad board format

Copperline reads KiCad board files (`.kicad_pcb`) without a loss. The items of the format are data, not C code. To support a new KiCad board format, add a data file and test boards. [A few fixed names](#names-and-rules-in-c) are in C.

| Question | Section |
| --- | --- |
| How do I read, copy or edit a board? | [Commands](#commands) |
| How do I find a part, pad or net on a board? | [Questions about a board](#questions-about-a-board) |
| How do I add a KiCad version? | [Add a KiCad version](#add-a-kicad-version) |
| What does the data file contain? | [Format data](#format-data) |
| When does a new version need a C change? | [Names and rules in C](#names-and-rules-in-c) |
| What does the reader refuse? | [Rules and limits](#rules-and-limits) |
| Where do KiCad and Copperline differ? | [Differences from KiCad](#differences-from-kicad) |

## Commands

```text
copperline inspect <board.kicad_pcb>
    [--part REF | --pad REF.PAD | --net NAME | --layer NAME | --object UUID
     | --list parts|nets|layers|zones] [--from N] [--limit N]
copperline roundtrip <board.kicad_pcb> --copy <new.kicad_pcb>
    [--edit-track <UUID> --edit-width <MM>]
```

**KiCad 11** is read-only. `inspect` without a question and `roundtrip` can read and copy a board that release candidate 1 saved. A [question](#questions-about-a-board), an edit and each other board command are refused. KiCad 11 has no stable release yet, and it saves the place of a footprint in another way.

The commands do not need a KiCad installation. They write one JSON document. An existing directory with a name that ends in `.kicad_pcb` is a [project](inspect-cli.md), not a board.

`inspect` checks the complete file and reports its format, its generator, its profile and the number of each object. An old `module` list is counted as a footprint. `skipped_items` names the lists that [KiCad skips](#skipped-items). The schema is `copperline.board-inspect.v1`.

With a question, `inspect` answers [about one object or one list](#questions-about-a-board).

`roundtrip` writes the board to a new file. The new name must end with `.kicad_pcb`, in lowercase letters. Without an edit, the copy has the same bytes as the original. The command never replaces an existing file and never changes the original. The schema is `copperline.board-copy.v1`.

The one supported edit changes the width of a track segment or arc. The UUID selects the track. Write the width in millimetres in the form that KiCad writes, for example `0.25`. The report gives the start, end and width before and after the edit in whole nanometres.

An edit has these steps:

1. Find the one object with the UUID. Refuse a missing UUID or a UUID that occurs more than one time.
2. Replace the bytes of the width number. All other bytes stay the same.
3. Read the complete result again with the rules of the board format. Refuse the edit if the result has an unknown item, or if more than this object changed.
4. Write the result to a private directory next to the new file. Read it back and compare it with the original outside the changed number.
5. Move the file to its new name without replacing a file, and read it back again.

## Questions about a board

A question reads the board, builds an index in memory and writes one JSON document with the schema `copperline.board-query.v1`. All lengths are whole nanometres, and all angles are degrees. Names are compared exactly. A UUID can have capital or small letters.

| Option | Answer |
| --- | --- |
| `--part U3` | Position, side, box and attributes of the part, and its pads with their nets. A pad with `"copper": false` has no copper: it is on no copper layer, such as an opening for paste or mask, or it is an unplated hole as large as its pad. The member is absent if a layer of the board is unknown |
| `--pad U3.12` | Position, size, drill, layers and net of each pad with this number. A reference or a number can have a dot too: `U3.1.2` finds the pad `1.2` of `U3` and the pad `2` of `U3.1` |
| `--net GND` | Number of pads, tracks, vias, zones and shapes, and each of these objects |
| `--layer F.Cu` | Type of the layer and the number of objects on it. `others` counts all other objects, such as text boxes, tables, dimensions, images and tuning patterns. The name of the user is accepted too |
| `--object <UUID>` | The object with this UUID |
| `--list parts` | All parts. The other lists are `nets`, `layers` and `zones` |

If the object is not on the board, the command succeeds with `"found": false`. If a UUID or a reference occurs more than one time, `matches` gives the number, and the answer describes the first object. For a part, `uuids` has the UUIDs of the first eight parts, or of fewer parts if the UUIDs are very long. Use `--object` with one of them.

A long answer comes in pages. `total` is the number of entries and `next` is the value of `--from` for the next page, or `null` after the last one. A reply has at most 3,000 bytes, which is at most about 1,500 tokens. A byte of a character outside ASCII counts as two bytes, because such a character needs more tokens. `--limit` sets the largest number of entries instead, and such a reply has at most 16,000 bytes. Only a very long path of the board file can make a reply longer.

A page always has at least one entry. If the first entry is too long, for example a pad with an outline for each of 32 layers, it has a short form with `"shortened": true`. The short form gives the number of outlines and layers (`outlines_count`, `copper_on_count`) and not their content. The same applies to `--object`. Repeat the question with `--limit 1` to get the complete entry. A name that needs more than 128 bytes in JSON is cut and ends with `...`.

**Copper on a layer.** KiCad can remove the unused copper of a pad or via from inner layers. `copper_on` lists the layers that always have copper. `copper_if_connected` lists the layers that have copper only if a track, a via or another pad connects there. A pad with a plated hole has all copper layers, as in KiCad, also when the file lists only some of them. A layer with a connection to a zone is in `copper_on`. The index does not calculate that connection. A back drill removes the copper of its layers: they are not in these lists, and `back_drill_nm` gives the diameter of the hole on `back_drill_layers`.

**Not in the index.** Copper texts, text boxes, tables, barcodes, images, dimensions and hatched shapes have no outline. A pad or via with a counterbore or a countersink (`"countersunk": true`) loses copper on layers that the index does not know. The index counts all these objects in `unmeasured_copper`, so a clearance check cannot treat such a board as complete. `--layer` gives the number for one copper layer.

### The index in C

`board_index.h` is the interface for other engine code. The index is a set of arrays in the one allocation of the board. `cp_board_index_build` reads the board two times: it counts the records, and then it stores them. After an edit, `cp_board_index_update` reads only the changed objects. It builds a new index if the change is in the layer table or in a `net` list, if a changed object names its net only by a number, or if there is no space. Both functions give the same index.

The index refuses some boards that KiCad does not write, with the reason `unsupported_object`: more than 128 layers, a curve without four points, more than 33 outlines in one pad, or two lists of primitives of one outline with another list of primitives between them.

### Speed

`.github/checks/board-speed.sh` measures these times. Each open uses a new process and a board that is not in the file cache. The times are 95th percentiles on a cloud machine with an Intel Xeon processor at 2.30 GHz and four cores.

| Board | Size | Open and index | Slowest answer | Proposed limits |
| --- | --- | --- | --- | --- |
| Panel with 500 parts, 2,000 pads and 500 nets | 2.3 MB | 29 ms | 0.015 ms | 1 s and 10 ms |
| KiCad demonstration board with 1,125 parts | 86 MB | 922 ms | 0.084 ms | 5 s and 10 ms |

The command line opens the board for each question. A program that keeps the board open needs only the time of the answer.

## Add a KiCad version

Use this procedure when a new KiCad version changes the board format number. It needs no C change, unless the new version changes [a name or rule in C](#names-and-rules-in-c). A KiCad patch that keeps the number needs only a new version in `writers`, or no change.

The new format is read-only until the last step. Copperline can read and copy its boards, but it refuses an edit. You can stop after step 7 and do the other steps later.

1. Read a board from the new KiCad version. The error shows its format number and generator version:

   ```sh
   copperline inspect new-board.kicad_pcb
   ```

2. Copy the newest file `profiles/kicad-<version>-board.json` to a file for the new version. Change `profile_id`, `kicad` and `format`. Set `"writers": []` and `"index": false`. Keep the old file, so Copperline can read both formats.
3. Copy the boards in `fixtures/boards/<old profile>/` to `fixtures/boards/<new profile>/`. Save each copy in `current` with the new KiCad version:

   ```sh
   kicad-cli pcb upgrade --force fixtures/boards/<new profile>/current/all-objects.kicad_pcb
   ```

   In the board in `legacy`, change only the format number.

4. Build Copperline and inspect the saved boards. An existing build finds the new file, so `cmake --build` is sufficient. Add each item in these two lists to the data file:

   - `unknown_items` names every distinct item without a rule, with its path, line, column and count. The path `kicad_pcb/footprint/pad/new_item` belongs in the context that `pad` uses. The name `*none` is a list without a name.
   - `skipped_items` names every distinct item that is accepted only because KiCad skips unknown lists in that place. A board that KiCad saved must not have such an item.

5. Compare the board parser and writer of the two KiCad releases. The test boards do not show an item that they do not use.

   - Add these items to the data file. Add an object for each one to a board in `current`, and save the board with KiCad again.
   - If KiCad does not write an item any more, move it to the legacy fields. Also add it to the board in `legacy`. KiCad removes the item from the boards in `current` when it saves them.

6. Run the tests. `unit_board_fixtures` lists each entry without a test board, each legacy entry in a `current` board, and each skipped item. `unit_board_format_data` checks the data and the C code.

   ```sh
   ctest --test-dir build/engine --output-on-failure -R 'board'
   ```

7. Read the KiCad demonstration boards with the new KiCad version. In `.github/checks/board-demos.sh`, set `commit` and `expected_boards` for the new version. The variable says that the format has no writer yet:

   ```sh
   COPPERLINE_BOARD_READ_ONLY=true .github/checks/board-demos.sh build/engine/copperline
   ```

8. Make the board index ready for the format. Compare the names and the meaning of positions with [the names in C](#names-and-rules-in-c). In KiCad 11, a footprint has `transform` in place of `at`, and its objects have positions in the library footprint. Then delete `"index": false`. Until then, each question about a board of the format is refused, so no answer has a wrong position.
9. **Last step: add the writer.** Do this only when steps 4 to 8 show no difference. Add the generator and its version to `writers`, build again, and run the comparison with the new KiCad version. It edits a track, lets KiCad save the board, and checks that only the edited track is different:

   ```sh
   cmake -D PROFILE=<new profile> -D REAL_KICAD_CLI=<new kicad-cli> \
     -D CLI="$PWD/build/engine/copperline" -D FIXTURES="$PWD/fixtures" \
     -D SCRIPTS="$PWD/engine/tests" -D WORK="$PWD/build/board-check" \
     -P engine/tests/case_board_real_kicad.cmake
   ```

   If it fails, remove the writer again.

The test `installed_board_new_format` does steps 2, 4 and 9 with a synthetic version. It adds a data file to an existing build, runs only the build, reads and copies a board with new items, and then adds the writer and edits the board. The change to a new KiCad program, its libraries and the schematic format is a separate task. See the [upgrade workflow](specs/2026-12-17-copperline.md#changing-kicad-versions).

## Format data

CMake reads every file `profiles/kicad-*-board.json`, checks it and writes sorted C tables. Each build looks for new, changed and removed files. An error stops the configuration with the name of the error, the file and the field. The board number in a file selects its table. Set `COPPERLINE_BOARD_FORMATS_DIR` to use another directory.

| Field | Content |
| --- | --- |
| `schema`, `adapter` | `copperline.kicad-board.v1` and `kicad` |
| `profile_id`, `kicad` | The name of the profile and the KiCad version |
| `format` | The 8-digit board format number |
| `writers` | Generators and generator versions whose boards can be edited. With an empty list, every board of the format is read-only |
| `index` | Optional. `false` if the board index does not know the positions of the format. Questions about its boards are then refused. The default is `true` |
| `root` | The context of the complete board |
| `counts` | The lists that `inspect` counts, as `context/list`. `context/list+other` adds other lists of the context to the same count. Each reported name and each list can occur once |
| `contexts` | The rules for the content of each kind of list |

A context has these fields. All fields except `name` are optional.

| Field | Content |
| --- | --- |
| `lists` | The child lists, as `name` or `name:context`. The context has the same name if it is not given |
| `words` | The words that can occur without quotes |
| `legacy_lists`, `legacy_words` | Items that this KiCad version reads and never writes |
| `values`, `max_values` | The kinds of other values (`number`, `string`, `symbol`, `bar`) and their largest number |
| `lengths` | How many of the first values are board lengths in millimetres, or `all` |
| `identity` | `true` if the value is the UUID of the list around it |

The list names `*word`, `*number` and `*string` accept every name of that kind. KiCad uses such lists for layer numbers and for the parameters of generated objects. The list name `*none` accepts a list without a name, such as `()` or `((xy 1 2))`. KiCad 10 has one such list: an empty group in `jumper_pad_groups`.

### Skipped items

KiCad 10 skips each unknown list in `general`, `stackup`, its layers, `pcbplotparams`, `units` and `unit`. The data has `*word` in `legacy_lists` for these places. Copperline accepts such a list, and the report names it in `skipped_items`. An old item that KiCad still reads there, for example the plot option `viasonmask`, has its own legacy entry and is not in the report. The list in the report has the same form and limit as `unknown_items`.

The parameters of a `generated` object also have free names, but KiCad keeps them. The report does not name them. Compare them in step 5 of the procedure.

### Names and rules in C

These names and rules are the same in every supported format. A KiCad version that changes one of them needs a C change.

| Subject | In C | File |
| --- | --- | --- |
| Header | `version`, `generator`, `generator_version` and the old `host`, at the start of the board. `version` is one whole number. The name of the root list comes from the data and is the same in all formats | `board_read.c` |
| Index | The names of the parts of pads, vias, zones, shapes and texts, and the layer names with `.Cu`. An item with another name is only a record with a type, UUID and layer | `board_index_*.c` |
| Track edit | `segment` and `arc` in the board, with one `start`, `end` and `width` | `board_edit.c` |
| Lengths | Millimetres in the file, whole nanometres in Copperline, and the coordinate limit of 2147483637 nm | `board_number.c` |
| Text | Lists in parentheses, words, numbers, strings with escapes, comments, the bar token of embedded files, and UTF-8 | `board_lex.c` |

A read-only format uses only the header, index, length and text rules.

## Rules and limits

| Limit | Value |
| --- | --- |
| Board file | 256 MiB |
| Nested lists | 64 |
| Distinct unknown items in a report | 32, with the total number of all items |
| Memory | One allocation: the size of the file and 128 bytes. A command that uses the board index adds free bytes for edits (at most 16 MiB) and 4 bytes for each byte of the board plus 1 MiB. No allocation is larger than 256 MiB and 128 bytes |
| Board for a question | The index has the memory that the board leaves. Each board up to 64 MB in the form that KiCad writes fits. A larger board fits if its objects need less memory: the 86 MB demonstration board needs 55 MB of the 183 MB that are left, but a 77 MB board of only vias stops with `limit_exceeded`. `inspect` without a question and `roundtrip` work up to 256 MiB |
| Skipped items in a report | 32, with the total number of all items |
| Track width | 0.000001 mm to 2147.483637 mm |

The commands use these exit codes and reasons. [The inspection reference](inspect-cli.md) gives the general error structure. An error of a board command also has the members `check` (what was tested), `object` (the file, object or argument), `measured` (the value) and `limit` (what is permitted). `recovery` is the next step. None of these members is empty.

| Exit | Meaning | Reasons |
| --- | --- | --- |
| `1` | A file operation failed | `read_close_failed`, `write_failed`, `verify_failed`, `publish_failed`, `cleanup_failed`, `edit_mismatch` |
| `2` | The input is not valid | `usage`, `missing_board`, `unreadable_board`, `not_a_board`, `malformed_board`, `limit_exceeded`, `object_not_found`, `object_ambiguous`, `object_not_a_track`, `object_incomplete`, `invalid_width`, `invalid_destination`, `destination_exists`, `staging_exists`, `source_changed` |
| `4` | The board or edit is not supported | `board_format_older`, `board_format_newer`, `board_format_not_indexed`, `unknown_board_items`, `read_only_board`, `edit_refused` |
| `7` | There is not enough memory | `out_of_memory` |

A list without a name in a place where the format has none is an unknown item. A malformed board is an error with a line and a column. Columns count bytes. The reader refuses invalid UTF-8 and NUL bytes.

**Older formats.** Copperline does not convert a board. Copy the board, run `kicad-cli pcb upgrade --force <copy>` with the KiCad version in the error, and use the copy. Keep the original. The error names the newest version whose boards can be edited.

**Length of the path.** The name of a copy has at most 110 bytes and its path at most 1,001. Windows permits 259 characters in a path, so a copy there has at most 237. Copperline needs the other 22 for its private directory beside the copy. If the name has 43 bytes or more, the path can have 1,022 bytes, or 259 characters on Windows. These limits are for the full path, after links, short names of Windows and mapped drives are resolved. No file stays if the path is too long. The first of these reasons that applies is given:

1. `usage`: the argument has 1,024 bytes or more.
2. `limit_exceeded`: the path as given has more than 1,022 bytes.
3. `invalid_destination`: the name has 128 bytes or more. Or the directory alone has more than 1,023 bytes after links are resolved, or on Windows more than 259 characters as given.
4. `limit_exceeded`: the resolved path is over the limit in bytes, or the name has 111 to 127 bytes.
5. `invalid_destination`: on Windows, the directory alone has more than 259 characters after links are resolved.
6. `publish_failed`: the resolved path is over the limit in characters of Windows.

**Access to a copy.** Copperline makes the copy in a private directory and moves it to its new name. The directory is `<name of the copy>.copperline-stage`, or `copy-<hash>.copperline-stage` if the name has more than 40 bytes. If a command stops before its end, the directory stays. The next copy with the same name is refused with `staging_exists`, and the message names the directory. On Linux and macOS, other users can read the copy if the `umask` permits it. On Windows, the copy keeps the permissions of the private directory: only the user who ran the command can open it. In a shared folder, run `icacls <copy> /reset` to use the permissions of the folder. The project command has the same behaviour on Windows, and its project copy is private to the user on every system.

**Read-only boards.** `writers` lists the tested generators. Copperline can inspect and copy a board from another generator or version if it has a supported format. The report has `"read_only": true` with the reason, and an edit is refused. KiCad writes only its major and minor version, for example `10.0`. The file cannot prove the exact KiCad patch or build that saved it.

**Lengths.** Copperline converts a length to whole nanometres with integer arithmetic. It uses the rounding rules in the KiCad source: a half nanometre rounds away from zero, and values above 2147.483637 mm become that value. `unit_board` checks these rules for fixed lengths, also at a half nanometre. No automatic test compares the result with KiCad for lengths with more than six decimals.

## Differences from KiCad

The data lists what each list can contain. It does not describe the order, required items or values of an item. KiCad can thus refuse a board that Copperline reads, for these reasons:

- An item is missing, occurs two times or is in the wrong position. An example is `locked` after the other items of a track.
- A name refers to a layer that does not exist, or a number is outside its range.
- One value too many occurs in a `generated` parameter, in the `net` of a pad, in `dimension` or in `paper`.
- An unknown item of `general` contains a list, for example `(new_item (value 2))`. KiCad skips only words, texts and numbers there.
- The name of a group has no quotes.
- A word or a number occurs after the first text in a group of `jumper_pad_groups`, for example `("1" 2)`.

Copperline refuses these items, which KiCad accepts and never writes:

- A text in the data of an embedded file, and a plain text or a nested group in `jumper_pad_groups`.
- A list in `net_tie_pad_groups`. KiCad reads its parenthesis as the name of a pad.
- A list without a name, or with a number or a text as its name, in a list that KiCad skips.
- A text in quotes as the name of a `generated` parameter.
- An unknown list in the options of a custom pad, and an unknown word in a pad property.
- An additional value in a row of the layer table or in a stackup layer.
- A checksum without quotes in an embedded file.
- The type or the error correction level of a barcode in quotes.

Copperline does not check electrical or geometric rules in this step. KiCad remains the reference for the content of a board.

## Evidence

- `unit_board_fixtures`: KiCad saved the boards in `fixtures/boards/kicad-10/current`. Together they use every item that is not legacy. The board in `legacy` uses every legacy item.
- The boards in `fixtures/boards/kicad-11` use all 1,409 items of the KiCad 11 data. On 2026-12-23, release candidate 1 saved its 19 demonstration boards again, and Copperline read each one without an unknown or skipped item. The parser and the writer in the KiCad source gave the list of items.
- `installed_versions_board`: Copperline reads and copies the KiCad 11 boards and refuses questions about them.
- `unit_board`: lengths, tokens, limits, cut files, unknown items, UUIDs and edits.
- `installed_board_inspect`, `installed_board_copy`, `installed_board_edit`, `installed_board_faults`: the installed commands.
- `installed_board_real_kicad`: KiCad 10.0.9 keeps an edited track when it saves the board again. Copperline and KiCad accept and refuse the same test items, for the expected reason.
- `.github/checks/board-demos.sh`: the hosted production job gets 19 KiCad demonstration boards at a pinned commit, saves copies with KiCad 10.0.9, and reads and copies each one. The counts in each report are equal to a separate count of the lines in the file.
- `unit_board_index`: positions, sizes and layers that KiCad 10.0.9 reports for the test board, names, nets, unused and drilled copper, repeated lists, memory limits, and 200 random changes with an update and a new index.
- `installed_board_inspect_query`: each question, its pages and its errors with the installed command.
- `unit_board_speed`: the speed limits for the panel. In a build with a sanitizer, the limits are five times larger (5 s to open the panel and 50 ms for an answer), and the test opens the panel fewer times and asks fewer questions. The test prints the limits that it used.
- Comparison by hand on 2026-12-23: the Python module of KiCad 10.0.9 and the index agree for all 19 demonstration boards, apart from the differences below. The comparison covers the pads, vias, tracks, zone fills, shapes, texts and parts. KiCad makes the box of an arc track larger than its copper by half the track width, and the index does not. The boxes of some arcs and polygons differ by less than 1 µm. This comparison is not an automatic test.
- `fuzz_replay` and `engine-fuzz`: the reader and the edit in the `board` mode.
