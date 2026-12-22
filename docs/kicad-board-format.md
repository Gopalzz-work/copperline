# KiCad board format

Copperline reads KiCad board files (`.kicad_pcb`) without a loss. The rules of the format are data, not C code. To support a new KiCad board format, add a data file and test boards.

| Question | Section |
| --- | --- |
| How do I read, copy or edit a board? | [Commands](#commands) |
| How do I add a KiCad version? | [Add a KiCad version](#add-a-kicad-version) |
| What does the data file contain? | [Format data](#format-data) |
| What does the reader refuse? | [Rules and limits](#rules-and-limits) |
| Where do KiCad and Copperline differ? | [Differences from KiCad](#differences-from-kicad) |

## Commands

```text
copperline inspect <board.kicad_pcb>
copperline roundtrip <board.kicad_pcb> --copy <new.kicad_pcb>
    [--edit-track <UUID> --edit-width <MM>]
```

The commands do not need a KiCad installation. They write one JSON document. An existing directory with a name that ends in `.kicad_pcb` is a [project](inspect-cli.md), not a board.

`inspect` checks the complete file and reports its format, its generator, its profile and the number of each object. The schema is `copperline.board-inspect.v1`.

`roundtrip` writes the board to a new file. Without an edit, the copy has the same bytes as the original. The command never replaces an existing file and never changes the original. The schema is `copperline.board-copy.v1`.

The one supported edit changes the width of a track segment or arc. The UUID selects the track. Write the width in millimetres in the form that KiCad writes, for example `0.25`. The report gives the start, end and width before and after the edit in whole nanometres.

An edit has these steps:

1. Find the one object with the UUID. Refuse a missing UUID or a UUID that occurs more than one time.
2. Replace the bytes of the width number. All other bytes stay the same.
3. Read the complete result again with the rules of the board format. Refuse the edit if the result has an unknown item, or if more than this object changed.
4. Write the result to a private directory next to the new file. Read it back and compare it with the original outside the changed number.
5. Move the file to its new name without replacing a file, and read it back again.

## Add a KiCad version

Use this procedure when a new KiCad version changes the board format number. It does not change C code. A KiCad patch that keeps the number needs only step 2 for a new generator version, or no change.

1. Read a board from the new KiCad version. The error shows its format number and generator version:

   ```sh
   copperline inspect new-board.kicad_pcb
   ```

2. Copy the newest file `profiles/kicad-<version>-board.json` to a file for the new version. Change `profile_id`, `kicad`, `format` and `writers`. Keep the old file, so Copperline can read both formats.
3. Copy the boards in `fixtures/boards/<old profile>/` to `fixtures/boards/<new profile>/`. Save each copy in `current` with the new KiCad version:

   ```sh
   kicad-cli pcb upgrade --force fixtures/boards/<new profile>/current/all-objects.kicad_pcb
   ```

   In the board in `legacy`, change only the format number.

4. Build Copperline and inspect the saved boards. The report lists every distinct unknown item with its path, line, column and count. Add each item to the data file. The path `kicad_pcb/footprint/pad/new_item` belongs in the context that `pad` uses.
5. Compare the board parser and writer of the two KiCad releases. Add the items that the test boards do not use. Add an object for each new item to a board in `current`. Move items that KiCad does not write any more to the legacy fields.
6. Run the tests. `unit_board_fixtures` lists each entry without a test board. `unit_board_format_data` checks the data and the C code.

   ```sh
   ctest --test-dir build/engine --output-on-failure -R 'board'
   ```

7. Run `.github/checks/board-demos.sh` with the new KiCad version and its source commit, to read the KiCad demonstration boards.

The test `installed_board_new_format` does this procedure with a synthetic version. It adds a data file, builds the engine, and reads and copies a board with a new list and a new word. The change to a new KiCad program, its libraries and the schematic format is a separate task. See the [upgrade workflow](specs/2026-12-17-copperline.md#changing-kicad-versions).

## Format data

CMake reads every file `profiles/kicad-*-board.json`, checks it and writes sorted C tables. An error stops the configuration with the name of the error, the file and the field. The board number in a file selects its table. Set `COPPERLINE_BOARD_FORMATS_DIR` to use another directory.

| Field | Content |
| --- | --- |
| `schema`, `adapter` | `copperline.kicad-board.v1` and `kicad` |
| `profile_id`, `kicad` | The name of the profile and the KiCad version |
| `format` | The 8-digit board format number |
| `writers` | Generators and generator versions whose boards can be edited |
| `root` | The context of the complete board |
| `counts` | The lists that `inspect` counts, as `context/list` |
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

The list names `*word`, `*number` and `*string` accept every name of that kind. KiCad uses such lists for layer numbers and for the parameters of generated objects.

## Rules and limits

| Limit | Value |
| --- | --- |
| Board file | 256 MiB |
| Nested lists | 64 |
| Distinct unknown items in a report | 32, with the total number of all items |
| Memory | The size of the file and 128 bytes, in one allocation |
| Track width | 0.000001 mm to 2147.483637 mm |

The commands use these exit codes and reasons. [The inspection reference](inspect-cli.md) gives the general error structure.

| Exit | Meaning | Reasons |
| --- | --- | --- |
| `1` | A file operation failed | `read_close_failed`, `write_failed`, `verify_failed`, `publish_failed`, `cleanup_failed`, `edit_mismatch` |
| `2` | The input is not valid | `usage`, `missing_board`, `unreadable_board`, `not_a_board`, `malformed_board`, `limit_exceeded`, `object_not_found`, `object_ambiguous`, `object_not_a_track`, `object_incomplete`, `invalid_width`, `invalid_destination`, `destination_exists`, `staging_exists`, `source_changed` |
| `4` | The board or edit is not supported | `board_format_older`, `board_format_newer`, `unknown_board_items`, `read_only_board`, `edit_refused` |
| `7` | There is not enough memory | `out_of_memory` |

A malformed board is an error with a line and a column. Columns count bytes. The reader refuses invalid UTF-8 and NUL bytes.

**Older formats.** Copperline does not convert a board. Copy the board, run `kicad-cli pcb upgrade --force <copy>` with the supported KiCad version, and use the copy. Keep the original.

**Read-only boards.** `writers` lists the tested generators. Copperline can inspect and copy a board from another generator or version if it has a supported format. The report has `"read_only": true` with the reason, and an edit is refused. KiCad writes only its major and minor version, for example `10.0`. The file cannot prove the exact KiCad patch or build that saved it.

**Lengths.** Copperline converts a length to whole nanometres with integer arithmetic. The result is the same as in KiCad, which rounds a floating-point value: a half nanometre rounds away from zero, and values above 2147.483637 mm become that value. Copperline accepts every length that KiCad accepts.

## Differences from KiCad

The data lists what each list can contain. It does not describe the order, required items or values of an item. KiCad can thus refuse a board that Copperline reads, for these reasons:

- An item is missing, occurs two times or is in the wrong position. An example is `locked` after the other items of a track.
- A name refers to a layer that does not exist, or a number is outside its range.
- One value too many occurs in a `generated` parameter, in the `net` of a pad, in `dimension` or in `paper`.

Copperline refuses these items, which KiCad ignores and never writes:

- A text in the data of an embedded file, and a plain text in `jumper_pad_groups`.
- An unknown list in the options of a custom pad, and an unknown word in a pad property.
- An additional value in a row of the layer table or in a stackup layer.

Copperline does not check electrical or geometric rules in this step. KiCad remains the reference for the content of a board.

## Evidence

- `unit_board_fixtures`: KiCad 10.0.8 saved the boards in `fixtures/boards/kicad-10/current`. Together they use every item that is not legacy. The board in `legacy` uses every legacy item.
- `unit_board`: lengths, tokens, limits, cut files, unknown items, UUIDs and edits.
- `installed_board_inspect`, `installed_board_copy`, `installed_board_edit`, `installed_board_faults`: the installed commands.
- `installed_board_real_kicad`: KiCad keeps an edited track when it saves the board again. Copperline and KiCad accept and refuse the same test items.
- `.github/checks/board-demos.sh`: the hosted production job gets 19 KiCad demonstration boards at a pinned commit, saves copies with KiCad 10.0.8, and reads and copies each one.
- `fuzz_replay` and `engine-fuzz`: the reader and the edit in the `board` mode.
