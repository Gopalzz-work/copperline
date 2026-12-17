# Automatic overview layout trial

This disposable experiment changes the root sheet of a copy. It does not place individual symbols on the child sheets. Do not use it to overwrite a working design. The generated files and customer projects are not committed.

## Run locally

Build both executables as described in the [prototype guide](README.md). Check the [selected KiCad installation](README.md#check-a-kicad-upgrade) before starting. Use a new output directory. The input directory and root schematic must have the same base name.

```sh
bun prototype/overview.mjs prototype/build/order.exe prototype/build/new-review path/to/project
```

Optional: set `COPPERLINE_CAPTIONS` to the path of a trusted JSON file. The outer key is the project name. The inner keys are the original sheet names and an optional `summary`. Captions explain the functions. They supply no positions, connections or routing instructions.

Open `before/review.pdf` and `after/review.pdf` under the project's output directory. Open the copied project in `after/` to inspect native sheet pins, labels and wires. `comparison.json` lists the order, lane count and pin index. The separate `resaved/` copy tests KiCad's own writer. These folders contain only the files needed for the schematic trial, not complete PCB projects.

## What the trial decides

- The adapter follows wire stubs to their labels, power symbols or no-connect marks. Only pairs of local labels define signal paths. The most connected sheet by pin count anchors the row. Single-neighbour inputs and isolated power sheets get separate space.
- `order.c` tries at most 120 orders with the anchor fixed. It rejects intersecting return intervals and scores distance, bends and direction. The C11 program handles up to six nodes and 64 directed connections. The A4 layout adapter accepts two to four main blocks, two input blocks and one isolated block.
- The Bun adapter aligns adjacent ports, routes longer paths below the blocks and rejects contact between independent routes. It replaces each pair of label stubs with a continuous named wire. It preserves sheet, sheet pin and power symbol identities. Redundant wire and label identities do not all survive. This is a complete overview redraw, not incremental editing.
- The checks compare full-project component references, named nets, pins and ERC findings before layout, after layout and after a KiCad re-save. The trial also checks repeatability and compares the untouched child schematic bytes. Matching a baseline does not approve an electrical defect.

## Observations on the two local projects

| Project | Project pages | Parts / nets | Straight paths | Paths with two bends | New ERC findings |
| --- | ---: | ---: | ---: | ---: | ---: |
| Elevator trim | 8 | 39 / 41 | 10 | 4 | 0 |
| Flap indicator | 6 | 25 / 46 | 12 | 1 | 0 |

The trim baseline had no ERC findings. The flap baseline had eight unconnected-pin errors, four undriven-power errors and five wire-end warnings. The trial preserved those findings. It did not repair or waive them.

Review the trim enable path and the flap motor winding and home paths using the [human editing exercises](../docs/specs/schematic-editing.md). Compare correct answers, time and sheet changes. Continuous paths alone do not establish that the drawing is faster for a person to review.
