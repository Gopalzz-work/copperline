# Schematic layout

The plan of [`copperline generate schematic`](schematic-generation.md) selects the style of each sheet. The style changes the drawing only. The components, nets, fields and identifiers of the symbols stay the same.

**A layout is a draft for a reviewer.** The rules below find overlaps and ambiguous crossings. They do not show that a drawing is good.

## Plan

`layouts` is optional. A sheet without an entry has the style `simple`.

```json
"layouts": [
  {
    "sheet": "inputs",
    "style": "detail",
    "paper": "A3",
    "groups": [
      { "heading": "Reference voltage", "components": ["R9", "R10", "C5"] }
    ]
  }
]
```

| Member | Content |
| --- | --- |
| `sheet` | The file of the sheet without the extension |
| `style` | `simple`, `detail` or `overview`. For `overview`, see [schematic overview](schematic-overview.md). |
| `paper` | Optional. The only paper that the layout can use: `A4`, `A3`, `A2`, `A1` or `A0`. Without it, Copperline uses the smallest paper that fits. The style `simple` ignores it. |
| `groups` | Optional. Functional groups with a `heading`. `components` has the names of the first instance of the sheet, as in the circuit. The styles `simple` and `overview` do not draw the groups. |
| `notes` | Optional. Engineering notes with a `text` (1 to 400 bytes) and an optional `source` (a requirement or a document, 1 to 63 bytes). Only the style `detail` draws them. |

The plan has at most 64 layouts, 256 groups and 256 notes. One layout has at most 32 notes. The page is the limit for the number of components on a sheet.

## Styles

`simple` puts each symbol unit in its own cell with labels. The cells are in rows.

`detail` makes one sheet for a circuit block:

- **Regions.** The title and the path of the sheet are above. The circuit is in the central region. The region at the right has the [pin index](#pin-index), and the region below has the [notes](#notes).
- **Sections.** Each section has a heading. The order is: ports, child sheets, the groups of the plan, connectors, signal conditioning, each device, supply bypass, bias, other components, test points and power flags. A section without a component does not appear.
- **Banks.** Resistors, capacitors and other parts with two vertical pins become columns. Parts in series are one column from the upper net to the lower net. Columns next to each other share their equal nets with a wire. A bank has at most six columns, and labels connect more columns.
- **Repeated channels.** Equal channels of one section have the same drawing and the same distance. The longest text of all channels gives the distance.
- **Devices.** Each unit has a short wire and a label at each connected pin.
- **Fields.** The reference and the value of a part in a bank are at the right of its body. The space is sufficient for the longest reference of all instances of the sheet.

`overview` shows the child sheets of a sheet as functional blocks with traceable paths. It has its own rules for sections and paper. See [schematic overview](schematic-overview.md).

A symbol is never turned, mirrored or made larger or smaller, so the pins and the polarity stay as in the library. The first pin of a stock resistor or capacitor is above. A bypass capacitor with pin 1 on the return net thus has the return net above. All items are on the 1.27 mm grid. A line with two sides gets two T junctions at different heights, never four wires at one point.

### Automatic sections

A component without a group gets its section from the circuit. State a group if the result is not the function that you mean.

| Section | Rule |
| --- | --- |
| Connectors | The reference starts with `J`, `P`, `CN` or `CON` |
| Test points | The reference starts with `TP` |
| Supply bypass | A part with two pins between two supply nets. If only one device without a group uses both nets, the part is in the section of this device. |
| Bias | One part with two pins between a supply net and another net |
| Signal conditioning | The other parts with two pins that have two nets |
| Device | A symbol with more than two pins. The heading is its value. |

A supply net has a pin of the type `power_in` or `power_out` on any sheet, or a power flag.

## Pin index

The style `detail` prints one table for each connector and for each other part with more than two pins. The tables are in the natural order of the references. A test point and a part with two pins have no table. All content comes from the circuit and the part records, not from the drawing.

| Column | Content |
| --- | --- |
| `Pin` | The physical number |
| `Function` | The function in the part record |
| `Net` | The name of the net on this sheet, `open`, or `not used` for a no-connect statement |
| `Goes to` | `power` for a supply net. In a file with several instances, the net must be a supply in each one. For another net, each other pin with its page, for example `R1.2 p3`. A part that is not fitted has `(not fitted)`. Without another pin: `no other pin`. |

A sheet file with several instances has one drawing for all of them:

- The heading and the cells have the reference of each instance, for example `Pins of U201/U301` and `R201/R301.2`.
- Only the pins of the same sheet have a name, without a page. `other sheets` at the end shows that the net has more pins.

A long cell continues on the next line. A long table continues in the next strip with the heading `Pins of U1, continued`. A strip that is wide, or more than one strip, makes the region for the circuit smaller.

Copperline uses the smallest permitted paper with space for the circuit and the index. If no permitted paper has the space for both, or if a table is larger than its limits, the sheet has the text `Pin index: not on this sheet. See the review drawings.` on two lines, and the paper is the smallest one for the circuit. The limits are 511 bytes for a heading, 510 bytes for one line of a cell, and a fixed space for the names and the tables of one sheet. A file with very many instances can have a longer heading. The index is never a reason for a refusal. `sheets` in the report and in the manifest gives `pin_index` for each instance:

| `pin_index` | Meaning |
| --- | --- |
| `on_sheet` | The complete index is on the sheet |
| `omitted` | The sheet says that it does not have the index |
| `not_applicable` | No part of the sheet has a table, or the style has no such index |

## Notes

The notes are below the circuit with the heading `Notes`. Each note has its number and its source: `1. Use a 1% divider. [REQ-7]`. Without a source, it ends with `[no source stated]`. Copperline does not check a note or its source.

- The region gets higher if the notes need more space, and the region for the circuit gets smaller. If the notes and the circuit do not fit on the largest permitted paper, the command stops with `layout_page_full`. If the notes alone do not fit, the message says so. A note is never left out.
- A layout with notes and another style is a refusal (`notes_not_supported`).
- No note is in the title block. The title block has the title, and the `revision` of the [plan](schematic-generation.md#input).

The identifier of a text in the index comes from the part, the column and the first pin of the text. The identifier of a note comes from its number. They do not change with the position or the paper. If a table continues at another pin, only the texts there get other identifiers.

## Rules and refusals

Copperline compares each sheet in the style `detail` or `overview` with these rules before it writes a file. No text gets smaller than 1.27 mm. A refusal has exit 2, and nothing is published.

| Reason | Meaning |
| --- | --- |
| `layout_page_full` | The sheet does not fit on the permitted paper. Select a larger paper or divide the circuit group. |
| `layout_off_page` | An element is outside the page or in the title block |
| `layout_overlap` | Two bodies or texts overlap, or a wire goes through one |
| `layout_contact` | Elements of two nets touch, a wire touches an open pin, or three wires meet without a junction |
| `layout_crossing` | A crossing is less than 1.27 mm from the end of a wire, a pin, a label or a junction, or four wires of one net meet at one point |
| `unknown_sheet`, `unknown_component`, `duplicate_layout`, `duplicate_component` | The plan names a wrong or repeated object |
| `notes_not_supported` | A layout with notes does not have the style `detail` |
| `unsupported_style` | This version does not have the style |

The width of a text is an estimate of 1.3 mm for each character at the usual size. A character that is wider can overlap. Look at the drawing.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic_layout` | The plan members, each rule with a layout that breaks it, aligned channels, groups, regions, page selection and stable text identifiers |
| `unit_schematic_index` | The rows of the pin index against the circuit, reused sheets, parts that are not fitted, open and unused pins, tables that continue, an omitted index, the notes, the revision, limits, refusals and stable text identifiers |
| `unit_schematic_random` | Random designs in the style `detail` and in the style `simple` keep their nets, obey the rules and do not depend on the order of the input. Each pin index agrees with the circuit. |
| `installed_schematic_real_detail` | Four input channels with stock symbols and KiCad 10.0.8: netlist, electrical rules, re-save, the same symbol identifiers in both styles, and a page that is too small. Each row of the pin index agrees with the netlist of KiCad, also after the re-save. |
