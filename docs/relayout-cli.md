# Layout change of an existing sheet

`copperline relayout` moves the blocks of one KiCad 10 sheet to new places. The result is a full copy of the project in a new directory. Only coordinates in the named sheet differ. The command works offline and does not need KiCad. It does not change the source project.

**The result is a draft for a reviewer.** Copperline proves that the connections are equal. It does not prove that the sheet is easy to read.

```sh
copperline relayout <project-dir-or-file> --sheet <file> --output <new-directory> [--lock <uuid>]... [--block <reference>]
```

| Option | Content |
| --- | --- |
| `--sheet` | The file name of the sheet, for example `power.kicad_sch`. All instances of this sheet change, because they use one file. |
| `--output` | A new directory outside the source project. |
| `--lock` | The identifier (`uuid`) of a symbol, child sheet, wire, label, mark or text. Its block keeps its places. Use the option again for more locks, at most 64. |
| `--block` | The reference of one part. Only its block, with the other blocks of its group, gets a new place. All others stay. The group can have at most 25 parts. |

| Exit | Meaning |
| ---: | --- |
| 0 | The copy was compared with the source and published. |
| 1 | Internal error or output error. |
| 2 | Invalid input or a refused sheet. Nothing was written. |

KiCad 10 does not read a `locked` statement in a schematic file. For this reason, only `--lock` gives a lock.

## What moves

A **block** has all elements that touch each other: symbols, child sheets, wires, labels, junctions and no-connect marks. It moves as one piece, in steps of 2.54 mm. Two wires that only cross do not touch, so they can be in two blocks.

| Element | Rule |
| --- | --- |
| A block | Moves. Its elements keep their order and their contacts. |
| The fields of a symbol or a child sheet | Move with it. |
| A text directly above a block, with less than 10.16 mm between them | Is a heading. It moves with the blocks of its group. |
| Each other text | Stays. No block covers it, and no block goes directly below it. |
| A block with a lock | Stays, with its heading. No block covers it. |

If a field, a label or a wire covers another element of the same block, the command adds grid steps of 1.27 mm. It adds each step in the shortest interval that has only wires. Wires get longer. A symbol and a child sheet keep their size and their pins, and no step goes through them. The number of elements does not change.

A field that covers its own symbol stays there, because this is the choice of the author.

### Groups with a heading

A heading names the block directly below it. The other blocks below and to the right of the heading are in the same group if each is less than 20.32 mm from another block of a group. If a block is below more than one heading, the lowest row of headings comes first, and in this row the nearest heading to the left. No other heading can be between a heading and its block.

The group stays together. The block directly below the heading stays first, and all texts of the heading keep their places above it. If an equal block has a longer text there, the heading goes higher. So a note above one part does not go to another part.

### Order on the page

The blocks without a heading come first. The groups with a heading come below them in rows. If the page is too small for this, a group can be at each free place.

The blocks stay in groups by function in this order. A group with a heading is at the place of the block directly below its heading. The reference prefixes select the group. If a block has more than one symbol, a device comes before a connector, and a connector comes before all others.

| Group | Blocks |
| --- | --- |
| Interface | Blocks without a symbol, such as the ports of the sheet. The labels give the order. |
| Connectors | `J`, `P`, `CN`, `CON` |
| Channels | Parts with two pins |
| Devices | `U`, `IC`, `Q`, `K`, `T`, and child sheets |
| Bypass | `C` with a pin on a supply |
| Bias | Other parts with two pins and a pin on a supply |
| Others | All other parts |
| Power flags | References that start with `#` |
| Test points | `TP` |

A supply is a net with a power input pin in the sheet. In a group, the references give the order. Equal blocks of a group are next to each other at equal distances, also when their values have different lengths. A block that is one grid step of 1.27 mm beside its equal blocks gets this step. Two blocks are equal if they have the same parts at the same distances and the same place in a grid step. The upper edges of the blocks of a row have a difference of less than 5.08 mm. Equal blocks have the space for their longest text above them.

The command uses the regions of a [generated sheet](schematic-generation.md): first the space for the circuit, then the page below the heading, and then the full page. If the groups do not fit, each block gets its own place. The title block stays free. The paper and the sizes of the texts do not change.

The same input gives the same bytes. A second change of the result moves nothing if the page has space for the rows of groups.

## Checks before the publication

The command writes the copy to a private directory next to the output, reads it again and compares it with the source:

| Result in `equal_after_readback` | Comparison |
| --- | --- |
| `nets` | The groups of all pins, labels and wires in all instances, also the open pins |
| `symbols` | Library identifiers, definitions, values, footprints, part numbers, units, references and fitted states |
| `names` | Labels, ports, sheet names and sheet files |
| `identifiers` | All identifiers |
| `places` | Each symbol, wire, label and mark is at its new place, and a locked one is at its old place. The comparison of the bytes covers the texts and the child sheets. |
| `bytes` | All other files and all other bytes of the sheet |

Only then does the directory get its final name. The command never replaces an existing directory.

## Refusals

| Reason | Cause |
| --- | --- |
| `usage` | A missing, repeated or unknown option |
| `missing_project`, `ambiguous_project`, `malformed_project` | The project file |
| `unknown_sheet` | The project does not use this file |
| `unknown_lock`, `repeated_lock` | The identifier is not in the sheet, or it is there or in the request twice |
| `nothing_to_move` | All blocks are locked, or the sheet has none |
| `unsupported_object` | An image, a graphic, a table, a text box or another unknown element, or a text angle that is not a multiple of 90 degrees |
| `generated_overview` | The sheet is a generated overview: it has the note `Signals go from left to right. Power is above the blocks, and feedback is below them.` without a change. Its notes and its index give the zones of the blocks, and they would be false after a move. |
| `unsupported_paper` | The page is not A4, A3, A2, A1 or A0 in landscape |
| `sheet_unsupported`, `sheet_malformed`, `unclear_contact`, `hidden_power_pin` | The project is not in the subset of the reader: symbols without rotation or mirror, no buses, no groups, and all sheets in one directory |
| `layout_overlap` | An element covers another one, and more space in a wire cannot separate them, or the sheet needs more than 8,192 added grid steps. This is also a refusal for two locked blocks or two free texts. |
| `layout_crossing` | Four wires meet at one junction, or two wires of one block cross within one grid step of a wire end, a pin, a label or a mark |
| `layout_page_full` | The blocks do not fit. Use a larger paper in KiCad, or divide the sheet. |
| `path_escape` | The project directory has a link or a special file |
| `destination_exists`, `staging_exists`, `invalid_destination` | The output directory |
| `limit_exceeded` | A limit of the next table |

| Limit | Value |
| --- | ---: |
| Files, directories, depth of the project directory | 256, 16, 8 |
| Entries in one directory | 128 |
| One file, all files | 16 MiB, 64 MiB, with the boards |
| Elements of the sheet, visible texts, text areas with bodies and pins | 16,384 each |
| Definitions in the sheet | 1,024 |
| Headings | 256 |
| Length of one visible text | 4,095 bytes |

## Report

The report has the schema `copperline.relayout.v1`. It gives the sheet, its instances, and the numbers of moved, stretched and locked blocks, of moved elements, longer wires and moved texts, and of equal and changed files. `not_checked` lists what the command does not check:

- The electrical rules. Run the check in KiCad.
- Readability.
- The width of a text with a text variable. The command uses the width of the name.
- A manifest such as `copperline-schematic.json`. It is copied without a change, so it has the hash of the earlier sheet.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_relayout` | Blocks, groups with headings, equal distances, the order of ports, free texts, crossings, added space, label directions, locks and refusals. Defects in the copy are found. Random sheets, random groups with blocks of different heights and generated projects stay equal. Each text stays above its block, and a second change moves nothing. |
| `installed_relayout` | The command without KiCad: each sheet of a project, other files, locks, refusals and equal output for equal input |
| `installed_relayout_real_kicad` | KiCad 10.0.9 gives the same netlist and the same findings of the electrical rules check before the change, after it, and after a re-save, with open pins and an unfitted part |
| `fuzz_replay` | The mode `relayout-sheet` changes damaged sheets and compares the connections |
