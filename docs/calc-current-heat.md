# Board current and heat

This page describes the calculators for direct current in copper and for the temperature of a board. They are in `engine/src/calc_copper*` and `engine/src/calc_heat*` (ticket #70). Each result has the fields of `calc.h`: a value, its range, the model, the limits of the model and a source.

No command uses these calculators yet. They need the real copper of a board, which comes from ticket #58.

## Questions and calculators

| Question | Function | Model | Range |
| --- | --- | --- | --- |
| What is the resistance of a straight track? | `cp_copper_trace` | `copper.trace.v1` | Limit |
| How much voltage and power does a net lose? | `cp_copper_solve` | `copper.sheet_drop.v1` | Limit |
| Where is the highest current density? | `cp_copper_solve` | `copper.sheet_density.v1` | None: always NOT CHECKED, with a guide |
| Which hole has the highest density in its plating? | `cp_copper_solve` | `copper.hole_density.v1` | None: always NOT CHECKED, with a guide |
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

The solver does not ignore an input that it cannot use. These inputs give NOT CHECKED:

- a current for the reference terminal that is not minus the sum of the other currents: the sum of all currents must be 0, within 1e-6 of the sum of their sizes. If not, a load is missing,
- a hole or a pad that touches no copper in its layers, also if it is only a little beside the copper. The solver compares the drawn shapes for this, with the edge tolerance,
- for heat, a hole that does not touch the board, and a piece of copper that is fully beside the box around the board outline,
- losses in the board that you give to `cp_heat_joule`: that function calculates the losses of one net itself,
- a net and a board with a different number of copper layers in `cp_heat_joule`: each loss has the number of its layer.

The solver does not find copper that is drawn in a cut-out of the board. For heat, it calculates that copper as not present.

## How the sheet solver works

Current in copper and heat in a board are the same problem: a flow in a stack of thin sheets, with holes between them. The solver divides the drawing into squares and makes two networks of resistors:

- The first network conducts at least as well as the board. A square that only touches copper is copper.
- The second network conducts at most as well as the board. Only a square that is fully copper is copper.

By the principles of Dirichlet and Thomson, the real power is between the powers of the two networks. The range of each potential follows from the same two solutions. The solver divides the squares with the largest difference until the range is small enough or the memory is full. A larger range is not an error: it shows what the solver knows.

The squares at the start are larger than most gaps in the copper. The first network then connects copper or pads that do not touch in the drawing. The flow takes the first of these false connections, so the other squares in the same gap seem to have no error. The solver finds these squares with the potentials of the second network: if copper on both sides of a square has a difference of more than 5 % of the highest potential, it divides the square.

The solver calculates the difference in two ways: from the powers of the full networks, and as a sum over all triangles. If they do not agree, the result is NOT CHECKED. The limit is 1e-6 of the power, or 2e-3 if the drawing has the heat of a current as squares. If the power of the first network is higher than that of the second one, the result is also NOT CHECKED. The solver also stops with NOT CHECKED if a terminal has no copper path, if one of its pads has no copper, if there is copper on a layer without data, or if the only path is thinner than the edge tolerance.

The memory of the solver (`CpSheetWork`, about 150 MB) comes from the caller. It has room for 131072 squares and 262144 nodes. A drawing that fills it takes 10 to 30 seconds. A board with 4 layers and many tracks can fill this memory, and its range is then wide. For the measured board below, the range of the hottest place is 50 % of its temperature rise, and the range of a transistor pad is 59 %.

## The highest current density

This version does not check a current density. The highest density in the copper and the highest density in the plating of a hole are always NOT CHECKED, with the reason "no complete proof of the range". So a comparison with a requirement also gives NOT CHECKED. The voltage drop, the power and the temperatures do not use the density.

`density_guide` and `hole_guide` show where to look first. Each one is one value in A/m2 with its place and its layer. It is not a limit, and the real density can be much higher.

The density is a mean in a square window with the current as the weight, because the density at an ideal sharp corner is infinite:

    density = integral of J^2 / integral of J

You give the side of the window. The solver moves it in steps of a quarter of its side and takes the highest mean of the two networks. It divides the squares at the highest places, and the squares where the drawn shapes show narrow copper. This makes the guide better, but it does not find each narrow place, for example a neck between two round edges. Use a window of at most 0.8 of the length of the shortest neck, and at most the distance between tracks. In a shorter neck, the mean is lower than the density of the neck.

### How good the guide is

The tests compare the guide with known values: necks, bends, slits, tracks beside a wide way, bridges and ladders of narrow tracks. They permit a value from 1/3 to 3 times the known one. The bends are nearer: the guide is 0.1 to 7 % above the exact value.

473 random drawings with narrow copper, each with 4000 and 12000 squares, gave 737 guides. In 656 of them (89 %), the guide is between 1/3 and 3 times a fine solution of the same solver. In 70 it is lower, and in 11 it is higher. In 164 guides (22 %), the value is more than 10 % too low. The other 209 solutions have no guide, because the voltage drop also has no result with so few squares. With too few squares, the place of the guide can be wrong.

### Known cases where the guide is too low

The reviews found these drawings. All values are for 1 A in copper of 35 um, in A/mm2. "Old range" is the range that an earlier version gave as CALCULATED. For some of them, the guide is better now, but nothing proves this for a similar drawing.

| Drawing | Real density | Old range | Guide now |
| --- | --- | --- | --- |
| Review 7: a bridge over a slit, with an edge tolerance of half its width | 143 to 167 | 0 to 60 | 56, at another place |
| Review 7: the same for a longer slit | 106 to 130 | 11 to 72 | 32 to 37 |
| Review 7: a bridge over a slit parallel to the current | 118 to 147 | 57 to 82 | 143 to 223 |
| Review 8: a chain of 14 islands with a very narrow bridge | 50 to 59 | 24 to 45 | 39 with 33000 squares, at another place; 61 with more |
| Review 9: two discs of 10 mm that overlap by 0.2 um, with a second way between them | About 200, by a formula | 84 to 100 | 96 or 322, for different targets |
| Review 9: a track of 0.18 mm with a neck of 0.4 mm x 0.09 mm, beside a way of 3 mm | 17.6 | 12.7 to 15.6 | 16 to 17, sometimes at another place of the track |

### What a person can do

Calculate the narrowest neck by hand:

1. Look at the place of the guide first. Then look at each other narrow place that can carry current: necks, spokes of pads, bridges between pours and thin tracks beside wide ones.
2. Measure the width there. Subtract the edge tolerance two times. Use the lowest thickness of the copper.
3. Use the current that goes through this place. If you do not know it, use the full current of the net: the sum of all currents that go into it. No neck has more.
4. The mean density in the neck is current / (width x thickness).
5. For a hole, use current / (pi x (drill - plating) x plating), with the lowest thickness of the plating.

Compare this value with the requirement. It is the mean in the neck. Near a sharp corner, the density is higher.

## Other comparisons

60 random winding tracks have a comparison of the voltage drop with an exact answer: the squares of the straight parts, and 0.5589 squares for each corner. They have 2 to 5 arms, with a distance of 0.08 to 1.5 times the width of the track. All 120 ranges contain this answer. The widest range goes from 0.91 to 1.14 of it.

## Published examples

The tests calculate each example with its printed input. Then they change one unit and check that the result does not match.

| Example | Printed | Calculated |
| --- | --- | --- |
| [TI SLYT273](https://www.ti.com/lit/pdf/slyt273): power plane with a source and loads, voltage at the load | 0.9929 V | 0.9934 to 0.9936 V |
| The same, four corners | 0.9952, 0.9939, 0.9991, 0.9966 V | 0.9958, 0.9945, 0.9992, 0.9970 V |
| [ROHM](https://techweb.rohm.com/?p=5048): track of 3 mm x 50 mm x 35 um at 25 degC | 8.17 mohm | 8.16 mohm |
| Ganssle and others, Embedded Hardware: Know It All (2008), appendix C, as quoted in the [specification](specs/2026-12-22-phase-2-pcb.md): track of 0.25 mm in 1 oz copper at 25 degC | 19 mohm for 1 cm | 19.5 mohm for 1 cm |
| [Chalmers, 2025](https://odr.chalmers.se/bitstreams/feaba1a8-7ebe-425c-ac44-2707e5485e9a/download), table 4.11: current density of 2 A in tracks of 0.5, 0.9 and 1.3 mm x 35 um | 114, 63.5, 44 A/mm2 | Guide: 120, 72, 53 A/mm2 |
| [TI SNVA419](https://www.ti.com/lit/pdf/snva419): 1 cm square of 1 oz copper | 71.4 K/W | 71.4 K/W |
| The same: thermal via | 261 K/W | 261 K/W |
| The same: 1 cm square of FR-4, 0.32 mm | 13.9 K/W | 13.9 K/W |
| The same: 1 cm2 to the air | 1000 K/W | 1000 K/W |
| The same: 15.29 cm2 for 1 W | 32.7 K | In a range of less than 2 K |
| Incropera and DeWitt, example 9.3: duct in still air | 246 W/m | 245.8 W/m |

The voltages of SLYT273 are up to 0.6 mV lower than the calculated ones. The article stops its iteration when no node changes by more than 1 uV. The test repeats this iteration: with the same stop it gives all printed digits, and without the stop it gives the calculated values. The comparison with the sheet solver permits 0.7 mV.

The quoted example of Ganssle has no resistivity and no exact thickness. The table uses a track of 10 mil in copper of 1.4 mil, and its result is 2.4 % higher than the printed number. With a width of 0.25 mm and a thickness of 34 to 38 um, the range contains the printed number.

ROHM does not print the resistivity. The value in the test, 1.68e-8 ohm m at 20 degC, comes from its graph for 25 degC and 100 degC.

We do not use equation 4 of [TI SLVA959B](https://www.ti.com/lit/pdf/slva959) (5.73 K/W for one via). It puts the diameters of the via into the formula for radii, so its result is 4 times too low.

We found no complete published example for these questions:

- the resistance of a plated hole: the test compares it with the formula for a tube,
- the hottest place of a board (`heat.board_peak.v1`): the test compares it with an exact answer, and the next section with a measured board,
- the heat of a current (`cp_heat_joule`): the test compares it with an exact answer.

The tests also compare the solver with other exact answers: a strip at three angles, a square corner (0.5589 squares), a ring, a heated disc, a board with two parts, and a strip that its own current heats.

## Comparison with measured boards

Two TI reference designs have layout files and published measurements. Their licences do not permit a copy in this repository. The comparison was made by hand on 2026-12-23 with KiCad 10.0.9, which imported the Altium files.

| Board and quantity | Predicted | Calculated range | Published | Error |
| --- | --- | --- | --- | --- |
| [TIDA-020065](https://www.ti.com/tool/TIDA-020065), 30 A, hottest place | 71.3 degC | 59.7 to 82.9 degC | 75.5 degC | -4.2 K |
| 30 A, marked spot | 56.6 degC | 38.7 to 74.5 degC | 54.6 degC | +2.0 K |
| 25 A, hottest place | 57.2 degC | 49.1 to 65.2 degC | 57.6 degC | -0.4 K |
| 25 A, marked spot | 47.4 degC | 35.5 to 59.3 degC | 44.6 degC | +2.8 K |
| [TIDA-00795](https://www.ti.com/tool/TIDA-00795), 30 A, test point TP2 to T2, with a shunt | 49.3 mV | 47.2 to 51.4 mV | 50 mV, in steps of 10 mV | -0.7 mV |
| The same as a resistance, from 5 A to 30 A | 1.64 mohm | 1.57 to 1.71 mohm | 1.82 mohm, +-0.09 | -10 % |
| Both boards, voltage drop of the copper alone | 0.41 to 0.64 mohm for TIDA-00795 | - | Not published | NOT CHECKED |
| TIDA-00795, temperature | - | - | Not published | NOT CHECKED |

The predictions use the middle of each input range. For the temperatures, the range of the solver is for these inputs only. It is much wider than the errors, so an error of 0.4 K does not show an accuracy of 0.4 K. The ranges of the voltage and the resistance include the tolerances of the copper, but not that of the shunt. The published resistance is above this range. TI does not publish some inputs. We assumed them: the coefficient of the lower side (5 to 12 W/(m2 K)), the power of the transistors (from their data sheet) and no heat in the connectors. With all tolerances, the range for the hottest place at 30 A is 43 to 127 degC. It contains the published value, but it shows that the cooling must be known better for a decision.

To repeat the comparison, use these files of 2026-12-23:

| | TIDA-020065 | TIDA-00795 |
| --- | --- | --- |
| Guide | [TIDUF43](https://www.ti.com/lit/pdf/tiduf43), thermal images on page 20 | [TIDUBK1](https://www.ti.com/lit/pdf/tidubk1), table 5 on page 27 |
| Layout | [TIDMD71](https://www.ti.com/lit/zip/TIDMD71), `Smart_Fuse.PcbDoc` | [TIDCC04](https://www.ti.com/lit/zip/TIDCC04), `TIDA-00795_PCBLayout.PcbDoc` |
| SHA-256 of the zip file | `42ae981c6978cde6f76388585498a39a5fe444b16d83dca62868a397a9ac3360` | `2fbff1dc6d1d33eab2d65966d2440c7df2cdb508ff37296cced2abfd8fcccf71` |
| Copper | 4 layers, 71/36/36/71 um, board 1.585 mm | 2 layers, 70 um, board 1.66 mm |

Import each layout with `kicad-cli pcb import --format altium`. Do not fill the zones again after the import, because the clearance setting is lost. In the imported board of TIDA-020065, the marked spot is at (149.5, 104.8) mm for 25 A and at (145.4, 106.5) mm for 30 A. The text of its guide gives a rise of 55.5 degC, but its image shows 50.5 K. The comparison uses the image.

## Limits

- Direct current and constant temperature only. There is no skin effect and no heating over time.
- A pad with its solder has one potential and one temperature. The part itself is not in the model.
- The highest current density is always NOT CHECKED. Calculate the narrowest neck by hand.
- The rule of 300 degC uses the upper limit of the calculated temperature. A solution with a wide range can thus be NOT CHECKED although the board is colder. A smaller `target` or smaller tolerances can correct this.
- A check of the temperature does not find thermal vias that are just outside their pad but still in its copper. In the test, the pad then has 101 to 107 degC instead of 99 to 105 degC. Ticket #58 must find this fault in the drawing. The temperature check finds vias that are outside the copper: 119 to 130 degC with a limit of 115 degC.
- The coefficients for still air have an error of 25 %. The correlations for a vertical surface and for an upper side have a step at a Rayleigh number of 1e9 and 1e7. If the inputs contain the step, the range contains the values on both sides of it, and it is wider than necessary. For the lower side of a small board, the Rayleigh number is below the limit of the correlation, and the result is NOT CHECKED. Give a measured or an assumed coefficient.
- The heat from other boards, walls and moving air is not in the model.
- The solver does not find the current of each part. It uses the currents that you give. The highest one must be between 1 nA and 100 kA.
- The list of losses always has the full power. For the heat of a current it needs room for 1024 places or more.

## Work that waits

- A checked density needs a new proof. It must cover narrow copper between round edges, both networks at the same neck, the place of the window and the edge tolerance.
- Ticket #58 gives the real copper of a board. Until then, only the tests make drawings.
- The routed boards of ticket #66 are necessary for the last criteria of ticket #70: the seeded faults of O4 on a real board and the evaluation board (F4) in one automatic run. The tests here have a narrowed pour and moved thermal vias as drawings. The third fault of O4, a pair over a split plane, is for tickets #58 and #64.
- A command that uses the solver must put `CpSheetWork` in the shared storage for commands (`engine/src/command_storage.h`, which comes from Phase 1). A separate static object of this size can make the Windows program too large to start.
