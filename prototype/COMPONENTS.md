# Component placement trial

This prototype applies the [overview style](OVERVIEW.md) to selected A4 child sheets. It works on existing KiCad drawings, not arbitrary netlists. It uses the original relative pin geometry and connectivity as constraints. It does not repair the circuit or write to the input project.

## Run

Build the executables as in the [prototype guide](README.md). Check the [selected KiCad installation](README.md#check-a-kicad-upgrade) before starting. Select the folder that contains the approved overview copy. Supply a new output directory and the child file stems, without extensions.

```sh
bun prototype/component-trial.mjs prototype/build/spacing.exe path/to/approved-copy prototype/build/details switches motor
```

Replace `switches` and `motor` with names from that copy. The optional `COPPERLINE_CAPTIONS` file supplies functional titles by project and sheet name. It does not supply coordinates. Use only trusted projects and executables. The runner copies the schematic files, project settings, library tables, project footprints and drawing sheet. It does not copy the PCB.

- `before/` contains the baseline. `candidate/` contains the editable layout and `review.pdf`. `resaved/` is a separate copy for KiCad's re-save check.
- Only use a run that finishes successfully and writes `comparison.json`. A failed run can leave partial evidence. The time for a sheet includes process startup and layout, not KiCad exports or verification.
- The review notes and pin tables describe the exported revision. Regenerate or review them after any electrical change. They are editable text, not live queries.

## Design

1. Read the embedded library pin locations for each symbol and unit. Preserve wire ends, labels, junction marks and pin spacing. A physical touch constrains placement. It does not establish an electrical connection.
2. Group physically related objects. Identify repeated filters, connectors, driver support circuits, test points and logic channels from symbols and ports. Place those groups in review regions. Pair bypass groups with supply labels and keep a separate test-point row.
3. For each axis, the C11 solver locks the intervals between a symbol and its pins. It distributes extra grid space to the shortest free wire intervals. It rejects contraction, malformed input, more than 64 axes and widths above 240 grid steps. The Bun adapter moves the native symbols, fields and wiring.
4. Where two switch channels have matching labels and preserve their order, draw continuous orthogonal paths. Keep the label names. Refuse a crossed channel order. Generate the pin index from the original KiCad netlist. Identify open pins, existing errors and do-not-populate parts.
5. Generate each sheet twice and require identical output. Compare symbol and pin UUIDs, unit, library, properties, BOM and fitted flags, and instance records. Check the full netlist and ERC findings against the baseline. Repeat after KiCad re-saves the copy. Require untouched sheets to remain unchanged in the candidate.

## Local observations

| Project | Changed detail sheets | Nets preserved | Existing ERC errors / warnings | New findings |
| --- | ---: | ---: | ---: | ---: |
| Elevator trim | 6 | 41 | 0 / 0 | 0 |
| Flap indicator | 4 | 46 | 12 / 5 | 0 |

The two A3 carrier sheets and both root overviews were unchanged. The flap project still needs electrical review. In particular, the KiCad netlist reports two open ground pins on the motor driver. A line touching another line in the PDF is not proof of a connection.

The selected layouts are family-specific. This is not a general router, a lossless editor or a proof of readability. Review fitted-state marks, connector orientation, field collisions and service notes in KiCad. Test new circuit families and incremental hand edits before adopting an engine design. The local project data and outputs stay outside Git.
