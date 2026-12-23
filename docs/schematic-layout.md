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

The plan has at most 64 layouts and 256 groups. The page is the limit for the number of components on a sheet.

## Styles

`simple` puts each symbol unit in its own cell with labels. The cells are in rows.

`detail` makes one sheet for a circuit block:

- **Regions.** The title and the path of the sheet are above. The circuit is in the central region. The region at the right is for a pin index, and the region below is for notes. Both stay empty for ticket #15.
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
| `unsupported_style` | This version does not have the style |

The width of a text is an estimate of 1.3 mm for each character at the usual size. A character that is wider can overlap. Look at the drawing.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic_layout` | The plan members, each rule with a layout that breaks it, aligned channels, groups, regions, page selection and stable text identifiers |
| `unit_schematic_random` | Random designs in the style `detail` and in the style `simple` keep their nets, obey the rules and do not depend on the order of the input |
| `installed_schematic_real_detail` | Four input channels with stock symbols and KiCad 10.0.8: netlist, electrical rules, re-save, the same symbol identifiers in both styles, and a page that is too small |
