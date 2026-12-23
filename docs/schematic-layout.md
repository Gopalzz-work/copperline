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
| `style` | `simple` or `detail`. `overview` is reserved for ticket #13 and gives `unsupported_style`. |
| `paper` | Optional. The only paper that the layout can use: `A4`, `A3`, `A2`, `A1` or `A0`. Without it, Copperline uses the smallest paper that fits. The style `simple` ignores it. |
| `groups` | Optional. Functional groups with a `heading`. `components` has the names of the first instance of the sheet, as in the circuit. The style `simple` ignores the groups. |

The plan has at most 64 layouts and 256 groups. The page is the limit for the number of components on a sheet.

## Styles

`simple` puts each symbol unit in its own cell with labels. The cells are in rows.

`detail` makes one sheet for a circuit block:

- **Regions.** The title and the path of the sheet are above. The circuit is in the central region. The region at the right is for a pin index, and the region below is for notes. Both stay empty for ticket #15.
- **Signal paths.** Each channel is one connected drawing that a reader follows from left to right. See [signal paths](#signal-paths).
- **Sections.** Each section has a heading. The order is: signal paths, the groups of the plan, ports, child sheets, connectors, signal conditioning, each device, supply bypass, bias, other components, test points and power flags. If the sheet has no signal path, the ports and the child sheets come first. A section without a component does not appear.
- **Banks.** Resistors, capacitors and other parts with two vertical pins become columns. Parts in series are one column from the upper net to the lower net. Columns next to each other share their equal nets with a wire. A bank has at most six columns, and labels connect more columns.
- **Repeated channels.** Equal signal paths are below each other, at most four in one column. Equal banks are next to each other. All have the same drawing and the same distance. The longest text of all channels gives the distance.
- **Devices.** Each unit outside a signal path has a short wire and a label at each connected pin.
- **Fields.** The reference and the value of a part in a bank are at the right of its body. The space is sufficient for the longest reference of all instances of the sheet.

A symbol is never turned, mirrored or made larger or smaller, so the pins and the polarity stay as in the library. The first pin of a stock resistor or capacitor is above. A bypass capacitor with pin 1 on the return net thus has the return net above. All items are on the 1.27 mm grid. A line with two sides gets two T junctions at different heights, never four wires at one point.

### Signal paths

A path has at most eight stages. A stage is a bank, such as a filter, or a unit of a device, such as an amplifier. One straight wire joins two stages, and the name of the net is on this wire.

| Element | Rule |
| --- | --- |
| Direction | A unit gives a signal at an output pin at its right side: `output`, `tri_state`, `open_collector` or `open_emitter`. It takes a signal at another pin at its left side. The signal comes into a bank at the upper end of its first column, and it goes out below a part. |
| Gain | A bank that starts at the output of a unit and goes back to an input of the same unit comes after the unit. If such a bank has an input signal too, the column of the input is first, and the bank comes before the unit. |
| Port | A port is at the left end of the path if the first stage takes its net and no output on the sheet gives it. A port is at the right end if the last stage gives its net. If the last stage is a bank, the net before the bank can go through it to a port. All other ports are in the section `Interface`, for example the port of a net between two stages, or a second input of a bank. |
| Feedback | If the output net of a unit goes back to the lowest or the highest pin at its left side, a wire goes around the body. Another feedback has a label. |
| Branch | If more than one stage takes a net, the first one is in the path. The other ones have a label with the same name. |
| Supply pins | If all signal units of a device are in paths, its other units are in the section `Supply pins and bypass`. Without other units, the heading is `Supply bypass`. |
| Equal paths | Equal paths come one after the other, also if the circuit has another path between them. A column has at most four. |
| Group of the plan | A path does not go from one group to another. |

Copperline compares each path alone with the rules below. If a path does not obey them, it becomes shorter, or its parts get labels. If the sheet does not fit on the permitted paper, Copperline tries paths with at most three stages, then with one stage, and then no paths.

### Automatic sections

A component without a group gets its section from the circuit. State a group if the result is not the function that you mean.

| Section | Rule |
| --- | --- |
| Connectors | The reference starts with `J`, `P`, `CN` or `CON` |
| Test points | The reference starts with `TP` |
| Supply bypass | A part with two pins between two supply nets. If only one device without a group uses both nets, the part is in the section of this device. |
| Bias | One part with two pins between a supply net and another net |
| Signal conditioning | The other parts with two pins that have two nets, if they are not in a signal path |
| Device | A symbol with more than two pins. The heading is its value. |

A supply net has a pin of the type `power_in` or `power_out` on any sheet, or a power flag.

## Rules and refusals

Copperline compares each detail sheet with these rules before it writes a file. No text gets smaller than 1.27 mm. A refusal has exit 2, and nothing is published.

| Reason | Meaning |
| --- | --- |
| `layout_page_full` | The sheet does not fit on the permitted paper. Select a larger paper or divide the circuit group. |
| `layout_off_page` | An element is outside the page or in the title block |
| `layout_overlap` | Two bodies or texts overlap, or a wire goes through one |
| `layout_contact` | Elements of two nets touch, a wire touches an open pin, or three wires meet without a junction |
| `layout_crossing` | A crossing is less than 1.27 mm from the end of a wire, a pin, a label or a junction, or four wires of one net meet at one point |
| `unknown_sheet`, `unknown_component`, `duplicate_layout`, `duplicate_component` | The plan names a wrong or repeated object |
| `unsupported_style` | This version does not have the style |

The width of a text is an estimate of 1.3 mm for each character at the usual size. A character that is wider can overlap. Look at the drawing.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic_layout` | The plan members, each rule with a layout that breaks it, aligned channels, signal paths with their ports and feedback, groups, regions, page selection and stable text identifiers |
| `unit_schematic_path` | Small circuits with signal paths: the direction of a signal, gain stages, ports, equal channels, groups, the paper limits, and each unit and port drawn once |
| `unit_schematic_random` | Random designs in the style `detail` and in the style `simple` keep their nets, obey the rules and do not depend on the order of the input |
| `installed_schematic_real_detail` | Four input channels with stock symbols and KiCad 10.0.8: netlist, electrical rules, re-save, the same symbol identifiers in both styles, and a page that is too small |
