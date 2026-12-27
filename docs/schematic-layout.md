# Schematic layout

The plan of [`copperline generate schematic`](schematic-generation.md) selects the style of each sheet. The style changes the drawing only. The components, nets, fields and identifiers of the symbols stay the same.

**A layout is a draft for a reviewer.** The rules below find overlaps and ambiguous crossings. They do not show that a drawing is good.

## Plan

`layouts` is optional. A sheet without an entry has the style `simple`. If an entry of the plan has the style `overview`, a sheet without an entry has the style `detail`.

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
- **Signal paths.** Each channel is one connected drawing that a reader follows from left to right. See [signal paths](#signal-paths).
- **Sections.** Each section has a heading. The order is: signal paths, the groups of the plan, ports, child sheets, connectors, signal conditioning, each device, supply bypass, bias, other components, test points and power flags. If the sheet has no signal path, the ports and the child sheets come first. A section without a component does not appear.
- **Banks.** Resistors, capacitors and other parts with two vertical pins become columns. Parts in series are one column from the upper net to the lower net. Columns next to each other share their equal nets with a wire. A bank has at most six columns, and labels connect more columns.
- **Repeated channels.** Equal signal paths are below each other, at most four in one column. Equal banks are next to each other. All have the same drawing and the same distance. The longest text of all channels gives the distance.
- **Devices.** Each unit outside a signal path has a short wire and a label at each connected pin.
- **Fields.** The reference and the value of a part in a bank are at the right of its body. The space is sufficient for the longest reference of all instances of the sheet.

`overview` shows the child sheets of a sheet as functional blocks with traceable paths. It has its own rules for sections and paper. See [schematic overview](schematic-overview.md).

A symbol is never turned, mirrored or made larger or smaller, so the pins and the polarity stay as in the library. The first pin of a stock resistor or capacitor is above. A bypass capacitor with pin 1 on the return net thus has the return net above. All items are on the 1.27 mm grid. A line with two sides gets two T junctions at different heights, never four wires at one point.

### Signal paths

A path has at most eight stages. A stage is a bank, such as a filter, or a unit of a device, such as an amplifier. One straight wire joins two stages, and the name of the net is on this wire.

| Element | Rule |
| --- | --- |
| Direction at a unit | A unit gives a signal at an output pin at its right side: `output`, `tri_state`, `open_collector`, `open_emitter` or `power_out`. It takes a signal at another pin at its left side. |
| Direction at a bank | The numbers of the pins of a resistor have no effect. The first of these nets that the bank has is its input: an output of a unit that does not get its signal through this bank, a port, an output in a feedback, a net with a part to a supply. A divider between two supplies has no input, and it gives its middle net. |
| Gain | A bank between the output and the input of an amplifier comes after the amplifier. If such a bank has an input signal too, the column of the input is first, and the bank comes before the unit. This is also so for a feedback over several units. |
| Shunt | A bank with parts from one signal to a supply only is before the unit that takes the signal, and the wire goes through it. |
| Port | A port is at the left end of the path if the first stage takes its net and no output on the sheet gives it. A port is at the right end if the last stage gives its net. The net at the outer side of the first or of the last bank can go through this bank to a port. All other ports are in the section `Interface`, for example the port of a net between two stages, or a second input of a bank. |
| Feedback | If the output net of a unit goes back to the lowest or the highest pin at its left side, a wire goes around the body. For another feedback, for example through the resistors of a gain, Copperline searches for a wire. |
| Side parts | A pull resistor, a filter that is not a stage, a connector or a test point hangs on the wire of the path. All its signals that are in a path must be in this one, so a connector of two channels stays in its section. The ports of a connector are at its pins. |
| Branch | If more than one stage takes a net, the first one is in the path. The other ones have a label with the same name. |
| Supplies | A supply has a name at each pin and no wire between the parts. Only in the section of one device with a `power_out` pin, which is a regulator, the supplies are signals with wires, capacitors and ports. The section is a group of the plan, or all parts without a group. |
| Regulator | The regulator is the source of its path. The parts at its output, such as the divider of an adjustable regulator or a lamp, are after it. |
| Supply pins | If all signal units of a device are in paths, its other units are in the section `Supply pins and bypass`. Without other units, the heading is `Supply bypass`. |
| Equal paths | Equal paths come one after the other, also if the circuit has another path between them. A column has at most four. |
| Group of the plan | A path does not go from one group to another. |

Each connected piece of wire has one name, so that a reader finds the net in the netlist. If a wire joins two pieces, the second name goes away. A piece without a wire to the others keeps its own name. A label takes the place of a wire only if the wire would break a rule, or if the net goes to another path, another group or another sheet.

**Wire search.** `schem_layout_route.c` finds the cheapest wire between two pieces of a net on the 1.27 mm grid. A step costs 1, a bend 8 and a crossing 30, so a short wire with few bends and crossings wins. The wire does not touch a body, its edge, a text or a pin of another net. The rules below then check the drawing. If they refuse it, the wire goes away and the labels stay. At the end, no wire has a loose end.

**Free space.** The bodies in a path have a space of at least 1.27 mm between them, and no wire is on the edge of a body. A graphic can go past the end of a pin, for example the light arrows of an LED. If the end of the pin is not more than 2.54 mm inside the area of the graphics, the body stops there for all rules. A hidden pin of the type `no_connect` does not change the body. Each other hidden pin has the same rule as a visible pin. A symbol with a connected pin at a greater depth gives `layout_overlap`.

Copperline compares each path alone with the rules below. If a path does not obey them, it becomes shorter, or its parts get labels. If the sheet does not fit on the permitted paper, Copperline tries smaller paths in this order: at most three stages, eight stages and then three without side parts, one stage with and without side parts, and no paths.

### Automatic sections

A component without a group gets its section from the circuit. State a group if the result is not the function that you mean.

| Section | Rule |
| --- | --- |
| Connectors | The reference starts with `J`, `P`, `CN` or `CON`, and the part is not at the side of a path |
| Test points | The reference starts with `TP`, and the part is not at the side of a path |
| Supply bypass | A part with two pins between two supply nets. If only one device without a group uses both nets, the part is in the section of this device. |
| Bias | One part with two pins between a supply net and another net, if it is not at the side of a path |
| Signal conditioning | The other parts with two pins that have two nets, if they are not in a signal path |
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
| `layout_wire` | A wire has no length, or it is not horizontal or vertical |
| `layout_name` | A wire at a pin of a component has no name |
| `layout_crossing` | A crossing is less than 1.27 mm from the end of a wire, a pin, a label or a junction, or four wires of one net meet at one point |
| `unknown_sheet`, `unknown_component`, `duplicate_layout`, `duplicate_component` | The plan names a wrong or repeated object |
| `notes_not_supported` | A layout with notes does not have the style `detail` |
| `unsupported_style` | This version does not have the style |

The width of a text is an estimate of 1.3 mm for each character at the usual size. A character that is wider can overlap. Look at the drawing.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic_layout` | The plan members, each rule with a layout that breaks it, aligned channels, signal paths with their ports and feedback, groups, regions, page selection and stable text identifiers |
| `unit_schematic_path` | Small circuits with signal paths: the direction of a signal, gain stages, ports, side parts, regulators, equal channels, groups, the paper limits, each unit and port drawn once, free space around each body, one name on each piece of wire and no loose wire. 100 random circuits with amplifiers, filters, connectors, test points, regulators and groups. |
| `unit_schematic_index` | The rows of the pin index against the circuit, reused sheets, parts that are not fitted, open and unused pins, tables that continue, an omitted index, the notes, the revision, limits, refusals and stable text identifiers |
| `unit_schematic_random` | Random designs in the style `detail` and in the style `simple` keep their nets, obey the rules and do not depend on the order of the input. Each pin index agrees with the circuit. |
| `installed_schematic_real_detail` | Four input channels with stock symbols and KiCad 10.0.9: netlist, electrical rules, re-save, the same symbol identifiers in both styles, and a page that is too small. Each row of the pin index agrees with the netlist of KiCad, also after the re-save. |
