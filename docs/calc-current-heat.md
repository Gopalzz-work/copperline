# Board current and heat

This page describes the calculators for direct current in copper and for the temperature of a board. They are in `engine/src/calc_copper*` and `engine/src/calc_heat*` (ticket #70). Each result has the fields of `calc.h`: a value, its range, the model, the limits of the model and a source.

No command uses these calculators yet. They need the real copper of a board, which comes from ticket #58.

## Questions and calculators

| Question | Function | Model | Range |
| --- | --- | --- | --- |
| What is the resistance of a straight track? | `cp_copper_trace` | `copper.trace.v1` | Limit |
| How much voltage and power does a net lose? | `cp_copper_solve` | `copper.sheet_drop.v1` | Limit |
| Where is the highest current density? | `cp_copper_solve` | `copper.sheet_density.v1` | Estimate |
| Which hole has the highest density in its plating? | `cp_copper_solve` | `copper.hole_density.v1` | Estimate |
| What is the thermal resistance of a straight piece? | `cp_heat_slab` | `heat.slab.v1` | Limit |
| What is the thermal resistance of a surface? | `cp_heat_face` | `heat.face.v1` | Limit |
| How well does still air cool a surface? | `cp_heat_still_air` | `heat.air_vertical.v1`, `heat.air_up.v1`, `heat.air_down.v1` | Estimate |
| How hot is each part of the board? | `cp_heat_solve` | `heat.board_source.v1` | Limit |
| Where is the hottest place, and how hot is it? | `cp_heat_solve` | `heat.board_peak.v1` | Estimate |
| How hot does the current make the board? | `cp_heat_joule` | `copper.warm_sheet_drop.v1`, `heat.board_source_with_current.v1` and the estimates above | Estimate |

"Limit" means that the exact solution of the model is in the range for all inputs in their tolerances. "Estimate" means that this is probable, but not proven.

`cp_heat_solve` gives an estimate for each part when the board also has the heat of a current, because the places of that heat are calculated.

## Inputs

Each input is a range from a low to a high value. Copperline does not invent an input. A result with a missing input is NOT CHECKED and names the input. A result with an input outside the limits of the model is NOT CHECKED and gives both numbers. A board that gets hotter than 300 degC in the calculation is also outside of the model, and all its temperatures are NOT CHECKED.

You must give these inputs, because a board file does not have them:

- the current at each terminal, or the heat of each part,
- the thickness of the copper and of the plating, with tolerances,
- the distance between the drawn and the real edge of the copper,
- the resistivity of the copper and its temperature,
- for heat: the conductivity of the copper and of the board, the coefficients of the two sides, and the ambient temperature.

## How the sheet solver works

Current in copper and heat in a board are the same problem: a flow in a stack of thin sheets, with holes between them. The solver divides the drawing into squares and makes two networks of resistors:

- The first network conducts at least as well as the board. A square that only touches copper is copper.
- The second network conducts at most as well as the board. Only a square that is fully copper is copper.

By the principles of Dirichlet and Thomson, the real power is between the powers of the two networks. The range of each potential follows from the same two solutions. The solver divides the squares with the largest difference until the range is small enough or the memory is full. A larger range is not an error: it shows what the solver knows.

The solver calculates the difference in two ways: from the powers of the full networks, and as a sum over all triangles. If they do not agree, the result is NOT CHECKED. The solver also stops with NOT CHECKED if a terminal has no copper path, if one of its pads has no copper, if there is copper on a layer without data, or if the only path is thinner than the edge tolerance.

The memory of the solver (`CpSheetWork`, about 110 MB) comes from the caller. It has room for 131072 squares and 262144 nodes. A drawing that fills it takes 10 to 30 seconds. A board with 4 layers and many tracks fills this memory, and its range is then about 20 % of the temperature rise.

## Published examples

The tests calculate each example with its printed input. Then they change one unit and check that the result does not match.

| Example | Printed | Calculated |
| --- | --- | --- |
| [TI SLYT273](https://www.ti.com/lit/pdf/slyt273): power plane with a source and loads, voltage at the load | 0.9929 V | 0.9934 to 0.9936 V |
| The same, four corners | 0.9952, 0.9939, 0.9991, 0.9966 V | 0.9958, 0.9945, 0.9992, 0.9970 V |
| [ROHM](https://techweb.rohm.com/?p=5048): track of 3 mm x 50 mm x 35 um at 25 degC | 8.17 mohm | 8.17 mohm |
| [Chalmers, 2025](https://odr.chalmers.se/bitstreams/feaba1a8-7ebe-425c-ac44-2707e5485e9a/download), table 4.11: current density of 2 A in tracks of 0.5, 0.9 and 1.3 mm x 35 um | 114, 63.5, 44 A/mm2 | 110 to 127, 60 to 70, 43 to 53 A/mm2 |
| [TI SNVA419](https://www.ti.com/lit/pdf/snva419): 1 cm square of 1 oz copper | 71.4 K/W | 71.4 K/W |
| The same: thermal via | 261 K/W | 261 K/W |
| The same: 1 cm square of FR-4, 0.32 mm | 13.9 K/W | 13.9 K/W |
| The same: 1 cm2 to the air | 1000 K/W | 1000 K/W |
| The same: 15.29 cm2 for 1 W | 32.7 K | In a range of less than 2 K |
| Incropera and DeWitt, example 9.3: duct in still air | 246 W/m | 245.8 W/m |

The voltages of SLYT273 are up to 0.55 mV lower than the calculated ones. The article stops its iteration when no node changes by more than 1 uV. The test repeats this iteration: with the same stop it gives all printed digits, and without the stop it gives the calculated values. The comparison with the sheet solver permits 0.7 mV.

ROHM does not print the resistivity. The value in the test, 1.68e-8 ohm m at 20 degC, comes from its graph for 25 degC and 100 degC.

We do not use equation 4 of [TI SLVA959B](https://www.ti.com/lit/pdf/slva959) (5.73 K/W for one via). It puts the diameters of the via into the formula for radii, so its result is 4 times too low.

We found no complete published example for these questions:

- the resistance of a plated hole and the density in its plating: the test compares them with the formula for a tube,
- the hottest place of a board (`heat.board_peak.v1`): the test compares it with an exact answer, and the next section with a measured board,
- the heat of a current (`cp_heat_joule`): the test compares it with an exact answer.

The tests also compare the solver with other exact answers: a strip at three angles, a square corner (0.5589 squares), a ring, a heated disc, a board with two parts, and a strip that its own current heats.

## Comparison with measured boards

Two TI reference designs have layout files and published measurements. Their licences do not permit a copy in this repository. The comparison was made by hand on 2026-12-23 with KiCad 10.0.9, which imported the Altium files.

| Board and quantity | Predicted | Published | Error |
| --- | --- | --- | --- |
| [TIDA-020065](https://www.ti.com/tool/TIDA-020065), 30 A, hottest place | 71.5 degC | 75.5 degC | -4.0 K |
| 30 A, marked spot | 56.9 degC | 54.6 degC | +2.3 K |
| 25 A, hottest place | 57.3 degC | 57.6 degC | -0.3 K |
| 25 A, marked spot | 47.6 degC | 44.6 degC | +3.0 K |
| [TIDA-00795](https://www.ti.com/tool/TIDA-00795), 30 A, test point TP2 to T2, with a shunt | 49.3 mV | 50 mV, in steps of 10 mV | -0.7 mV |
| The same as a resistance, from 5 A to 30 A | 1.64 mohm | 1.82 mohm | -10 % |
| Both boards, voltage drop of the copper alone | 0.41 to 0.64 mohm for TIDA-00795 | Not published | NOT CHECKED |
| TIDA-00795, temperature | - | Not published | NOT CHECKED |

The predictions use the middle of each input range. TI does not publish some inputs. We assumed them: the coefficient of the lower side (5 to 12 W/(m2 K)), the power of the transistors (from their data sheet) and no heat in the connectors. With all tolerances, the range for the hottest place at 30 A is 41 to 134 degC. It contains the published value, but it shows that the cooling must be known better for a decision.

## Limits

- Direct current and constant temperature only. There is no skin effect and no heating over time.
- A pad with its solder has one potential and one temperature. The part itself is not in the model.
- The current density is the mean over the copper in a square window. At a sharp inner corner it depends on the size of the window, so a limit must name the window.
- Use a window that is not larger than the width of the narrowest copper. A longer neck that is narrower than the window is correct, but a neck that is also shorter than the window looks less dense than it is.
- The coefficients for still air have an error of 25 %. For the lower side of a small board, the Rayleigh number is below the limit of the correlation, and the result is NOT CHECKED. Give a measured or an assumed coefficient.
- The heat from other boards, walls and moving air is not in the model.
- The solver does not find the current of each part. It uses the currents that you give. The highest one must be between 1 nA and 100 kA.
- The list of losses always has the full power. For the heat of a current it needs room for 1024 places or more.

## Work that waits

- Ticket #58 gives the real copper of a board. Until then, only the tests make drawings.
- The routed boards of ticket #66 are necessary for the last criteria of ticket #70: the seeded faults of O4 on a real board and the evaluation board (F4) in one automatic run. The tests here have a narrowed pour and moved thermal vias as drawings. The third fault of O4, a pair over a split plane, is for tickets #58 and #64.
- A command that uses the solver must put `CpSheetWork` in the shared storage for commands (`engine/src/command_storage.h`, which comes from Phase 1). A separate static object of this size can make the Windows program too large to start.
