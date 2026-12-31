# Schematic overview

An overview shows the child sheets of a sheet as functional blocks. A person can follow a command from the controller to the load, and the return path back, without a search for a label. The result is a draft. A person must review it.

The plan of [`copperline generate schematic`](schematic-generation.md) selects the style for one sheet file. There is an example with a guard interlock and a motor driver in [the fixtures](../fixtures/schematic/motor-control.plan.json).

```json
"layouts": [{"sheet": "motor-control", "style": "overview"}],
"overview": {
  "controller": "c_u2",
  "blocks": [
    {"instance": "/INTERLOCK", "role": "Passes the commands only while the guard is closed.", "order": 2}
  ]
}
```

| Member | Content |
| --- | --- |
| `layouts[].sheet` | The name of the sheet file without its extension. The root sheet has the name of the project. |
| `layouts[].style` | `overview` |
| `layouts[].paper` | Optional. The only permitted paper, `A4` through `A0`. Without it, Copperline selects the paper. |
| `overview.controller` | Optional. The `source_component_id` of the part for the pin index |
| `overview.blocks[].instance` | The group path of a child sheet |
| `overview.blocks[].role` | One sentence about the function of the block, up to 255 bytes |
| `overview.blocks[].order` | A whole number from 1 through 999. A block with a lower number is farther left. |

A block must state a role, an order or both. If a sheet file is used more than one time, state each of its child sheets for one instance only.

The other sheets of a plan with an overview have the style `detail`, if `layouts` does not state another style. Thus a person can follow the wires of the overview into the child sheets. State `simple` for a sheet that must have labels only.

## What the drawing shows

- **Blocks.** Each block has its functional title, its page, its sheet name, its file and its role. If the plan does not state the role, the drawing says so. Copperline does not invent one.
- **Order.** Signals go from left to right. The first aim is that no signal goes back to an earlier block. The second aim is short connections. An order in the plan is stronger than both. The ports of the overview itself are at the left and the right end.
- **Straight wires.** A signal between two adjacent blocks is one straight wire between two pins at the same height.
- **Lanes.** Each other path has its own lane: power above the blocks, signals that pass a block below them, and feedback below those. A wire of one net can cross a wire of another net, but they never touch.
- **Jumps.** A path that cannot be one wire has a label at each end. The note at a block names the other ends with the zone of the paper, for example `to CONTROL (A2)`. A part or a power flag of the overview has a list below it, with one line for each net. If there are too many ends for a note, it refers to the index of the paths.
- **Index of the paths.** It lists each net with two or more ends on the sheet that is not one straight wire, with its kind, its sources and its destinations.
- **Pin index of the controller.** Only the overview of the root sheet has it. It lists each pin of the part record with its function, its net and the pins at the other end with their pages. The name of the net is the one on the overview, or else the one on the sheet of the part. If the overview has another net with that name, the path of the sheet comes first, for example `/CONTROL/OUT`. A supply net has `power` in place of the pins. It marks open pins and parts that are not fitted. If the plan does not state the controller, Copperline uses the part with the most connected pins, and the title says so.

The parts of the overview sheet itself and the power flags are below the blocks.

If a sheet file is used more than one time, one drawing shows all its instances. Then a note has the reference of the part in each instance, for example `to R201/R401.2 (B1)`, and a block has no page number.

### Directions and power

Directions come only from the pin types of the part records. An output, a power output, a three-state, an open-collector and an open-emitter pin drive a net. If no pin drives it, the ends without an input are the sources. If there is no such end, the ends with an input and another pin are the sources. If all ends are equal, the direction is not known and the index has `not stated`. The parts of the overview itself are ends too. A port is at the right end if the sources of its net are inside the sheet and not outside. Otherwise it is at the left end. A net is power if it has a power pin or a power flag. A supply net without a pin that drives it has no source, because a passive part on it does not make power.

A path is feedback if one of its destinations is not to the right of all its sources. With more than one row, the order of all rows counts. In a reused sheet, the pins outside of all its instances are one end.

### Evidence for the indexes

Both indexes come from the connectivity graph of the input. Before publication, Copperline reads the finished sheets again and compares each pin and net with that graph. See [the comparison](schematic-generation.md#comparison-before-publication). The test with KiCad 10.0.9 compares the pin index with the netlist of KiCad after a re-save.

## Paper and limits

Copperline first tries one row of blocks on each permitted paper, from A4 to A0. Then it tries more rows. The last choice is labels and no lanes. It does not make a text smaller. A role has as many lines as necessary. A word that is longer than the block continues on the next line.

| Item | Limit |
| --- | ---: |
| Lanes of one kind in one row. More nets get labels. | 64 |
| Child sheets | 128 |
| Pins of all blocks on one sheet | 4,096 |
| Texts on one sheet | 8,192 |
| Length of the text of one index cell | 64 KiB |
| Work of the search for an order | 40,000,000 compared connections |

If the search reaches its limit, the drawing is correct but the order can be better. State the order in the plan.

## Report

The report and the manifest have one entry in `overviews` for each overview file:

| Member | Content |
| --- | --- |
| `file` | The sheet file |
| `order_search` | `complete` or `budget_reached` |
| `paths[].net` | The name of the net on the sheet |
| `paths[].path` | `straight_wire`, `power_lane`, `forward_lane`, `feedback_lane` or `labels` |
| `paths[].reason` | Why the path has labels: `part_on_sheet`, `more_than_one_row`, `too_many_lanes` or `paper_too_small`. Otherwise `null`. |

A net with labels can also have a wire between some of its ends.

## Refusals

| Reason | Meaning |
| --- | --- |
| `no_child_sheets` | The sheet has no blocks |
| `unknown_instance`, `duplicate_instance` | A block is not a child sheet, or the plan states it two times |
| `unknown_component` | The controller is not in the circuit |
| `overview_not_selected` | The plan states a block of a sheet that does not have the overview style, or a controller while the root sheet does not have it |
| `sheet_too_large` | The blocks, the parts and the indexes do not fit on the permitted paper |
| `limit_exceeded` | A limit of the table above |
| `layout_off_page`, `layout_overlap`, `layout_contact`, `layout_wire`, `layout_name`, `layout_crossing` | The finished drawing does not obey the drawing rules. This is a defect of Copperline. |

A refusal writes no project. Copperline does not change the circuit to make a drawing possible.

## Changes

A command writes a new directory and does not change an earlier revision. The same input in another order gives the same bytes. A change in one block changes only the files that show it. The identifiers of blocks, pins, wires and labels do not contain a position, so a new paper keeps them.

The notes and the indexes contain zones of the paper. `copperline relayout` thus refuses an overview with `generated_overview`. Generate the project again with another paper or order.

Copperline does not yet read the positions of an earlier revision. If a person moves or locks an object in KiCad, the earlier directory keeps it, and the new directory has the generated position. Ticket #17 adds edits of an existing sheet.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_schematic_overview` | Plan errors, order, lanes, notes and both indexes of the example against values written by hand, parts on the overview, reused overviews, long words, one changed block, limits, and random connections that stay equal after a read of the files |
| `unit_schematic_random` | Overviews with parts and with reused files in random hierarchies |
| `installed_schematic` | The report of the command for two overviews in one design: each path has a kind, and each path with labels has a reason. `copperline relayout` refuses both sheets. |
| `installed_schematic_real_overview` | The example with KiCad 10.0.9: netlist, electrical rules, re-save and the pin index against the netlist |
