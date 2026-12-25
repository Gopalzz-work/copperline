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

The density of an ideal sharp inner corner is infinite, so a limit for the density needs a size. This size is the window, which you give. The density in a window is a mean with the current as the weight:

    density = integral of J^2 / integral of J

The solver moves the window in steps of a quarter of its side and reports the highest mean. The middle of the window must be at copper. Then the solver divides the squares at the highest places and calculates again. The goal is a size of 1/8 of the window or less. If the memory is full before that, a result needs two things: the squares in the window with the highest density are not larger than 1/2 of the window, and the squares at each other place that can have the highest density are not larger than the window. If not, the density is NOT CHECKED. A layer whose density is below a quarter of the highest one does not need small squares.

The range goes from the highest lower value to the highest upper value of all windows and layers. The two values of a window come from the two networks.

### Narrow copper

Copper can be narrower than its squares: a thin track beside a wide way, a neck, a spoke of a pad, or a bridge over a slit that large squares close. Then the first network shows it too wide, and the second one does not have it. So its real density can be higher than both values. The density is CALCULATED only if there is no such place:

1. The drawn shapes tell which squares narrow copper can go through. "Narrow" means a width of up to 2.2 squares plus 3.4 times the edge tolerance. For each square at an edge, the solver draws the copper up to this distance. Narrow copper comes into this area at one place and leaves it at another one, or it ends at a pad or a hole. If the real edges can close or open a gap in their tolerance, or if the drawing is too fine, the solver takes the copper as narrow.
2. A piece of full copper without a path in the second network is also such a place: only narrow copper can join it.
3. The solver divides these squares, first the largest ones, down to a quarter of the edge tolerance. If one of them stays, the density is NOT CHECKED with the name "squares for narrow copper: use a larger window, a smaller edge tolerance or more squares".

The proof has five steps:

1. A piece of copper that is wider than 2.12 squares plus 2.83 tolerances has, at each angle, a path of squares that are fully copper. The solver also finds the squares that only several shapes together fill. So the second network has this copper.
2. If no square is left in the rules above, each piece of copper in the drawing is that wide, or no current goes along it. So the second network joins the same pieces as the drawing.
3. The second network only has squares that are fully copper. So it does not join other pieces, and a slit in the drawing is also open there.
4. So the drawing and the second network have the same ways for the current, for each number of narrow places and for each number of pads, holes and layers. Only the places of the edges are different, by the size of the squares there.
5. This does not hold if one place is left. An open or closed bridge changes the voltage over the others. So the solver uses no limit for the density in that case.

Narrow copper at three places does not count, because no current goes along it:

- a tip that joins only one piece of copper in the area around the square,
- a sharp corner: only two straight edges are near it. Two lines cross only one time, so there is no copper with an edge on each side. With an edge tolerance, or beside a pad, the two edges must cross in the area,
- a strip along one pad: it has the potential of the pad along its side.

The proof is about the ways of the current and not about the exact value. The value in a window comes from the squares, so it stays an estimate. If the second network has less than 1/3 of the density of the first one, the squares show the narrow place too roughly, and the density is NOT CHECKED with the name "squares for the density window".

The voltage drop, the power and the temperatures stay available, because their limits do not need these rules. When the density is NOT CHECKED for one of these two reasons, `density_guide` has the values of the two networks. They can only guide: the real density can be higher.

An upper limit is possible for one source and one sink: without all narrow copper, each resistance is the highest one, so no bridge has more than the full voltage of that network. We do not use it. In the random drawings below, it was 80 to 800 times higher than the density. It also needs a second proof for a window that contains only a part of a neck.

### What the result means

- In a neck of 1.25 windows or longer, the result is the density of the neck. The width, the position and the angle of the neck do not matter. So use a window of at most 0.8 of the length of the shortest neck.
- In a shorter neck, the result is lower than the density of the neck. For a neck with the length of the window, it can be up to 16 % lower, also with very small squares. For a neck of half the window, it is about half of the density of the neck or more.
- If other copper of the net is in the same window, the result is the mean of both. A thin track with little current can then be hidden by a wide track beside it. Use a window that is smaller than the distance between the tracks.
- The range includes 7 % for the position, the angle and the size of the squares. If the lower value is less than half of the upper one, the upper value has 5 % more, because then only the second network shows the end of a slit.
- A small neck can have less power than the range of the total power. If it is narrower than about two squares, the search for narrow copper finds it. If it is a little wider, the range can be wide. Use a smaller `target` if a net has long tracks and also small necks.
- The first network closes a slit that is narrower than its squares. If it closes the slit at one place only, all the current over the slit goes through this place, and the upper value is much too high. So the solver divides the squares there. If it closes the full slit, the upper value comes from the second network. The second network never has copper over an open slit. The lower value can be much too low. In the 800 drawings with slits below, the upper value is up to 14 times the lower one. For a bridge over a slit, the lower value can be 0.

The tests compare the density with values that do not come from this solver:

| Drawing | Reference |
| --- | --- |
| Necks of 1.25 to 2.4 windows, 1/20 to 1/4 of the window wide, at different positions and angles | Current / (width x thickness) |
| A neck of half the window, 1/5 of the window wide | 0.660 of the density in the neck, from finite differences |
| Two necks of 1/10 and 1/8 of the window with wide copper between them, 1/20 of the window wide | 0.305 and 0.350 of the density in the necks, from finite differences |
| A track with a square bend, for windows of 1/500, 1/10 and 3/10 of its width | 9.525, 2.596 and 1.807 times the density in the track, from a conformal map |
| Tracks of 0.02 to 0.24 mm beside a wide way of the same net | The number of squares of the two ways |
| Two slits with nearly the same depth in the edge of a track, 0.15 to 0.25 of the window wide | The formula for the end of a crack |
| Narrow bridges over slits, spokes, star points and pours in random drawings | A fine solution of the same solver |
| A track with a square bend and a neck behind it | The higher one of the two exact values |

At a square bend, the density near the inner corner is 0.7515 (w / r)^(1/3) times the density in a track of the width w, where r is the distance from the corner. The highest mean in a window follows from an integral of this map. At the end of a narrow slit with the depth d in the edge of a track of the width w, the density is the density in the track times sqrt((w / (pi r)) tan(pi d / (2 w))). The highest mean in a window of the side s is 1.994 times this value for r = s.

We also made 800 random drawings with 2 to 5 slits in the edge of a track. The slits are 0.1 to 0.4 windows wide, and the targets are 20 % and 30 %. 793 ranges contain the value from the formula. The other 7 drawings are NOT CHECKED. In a regular set of 810 drawings with two slits, 809 ranges contain this value and 1 drawing is NOT CHECKED.

For a narrow bridge over a slit, we made 240 random hairpins and calculated each one with 8 limits from 3000 to 40000 squares. The slits are 0.1 to 0.8 mm wide, and the bridges are 0.08 to 0.6 times as wide. In 1149 results, the range contains the middle value of a solution with all squares and a target of 5 %. The other 771 results are NOT CHECKED. No range is wrong. This compares the solver only with itself.

For narrow copper at each place, we made 1055 random drawings with `unit_calc_copper_random`. 941 of them have a slit from 0.08 to 0.8 mm at each angle, and copper of 0.08 to 0.7 times this width: a bridge over a slit across or parallel to the current, at a pad, at a round end, at a hole or on one of two layers, two bridges, a T-shaped slit, the spokes of a pad, a star point, two pours with rows of holes, and a neck. The other 114 drawings have chains and rings of islands, with weak strips to the other copper and narrow bridges between them. Half of all drawings have an edge tolerance of up to 0.8 times the width of the bridge. Each drawing has 4 limits for the squares and targets of 10 % and 30 %. In 2296 results, the upper value is not below the fine solution by more than the target. The other 1924 results are NOT CHECKED. No result is wrong. If the range of the fine solution is wide, the comparison uses its limits and not its middle value. An older version of the solver without a rule for narrow copper had wrong results in at least 32 of 589 such drawings.

This comparison uses the solver as its own reference. For a different reference, `unit_calc_copper_ladders` made 160 random ladders of 8 islands with 10 narrow tracks of 0.01 to 0.35 mm between them. A network of 10 resistors gives the current of each track, with the known value for a step in the width at each end. Each ladder has 4 limits for the squares and a target of 30 %. In 426 results, the upper value is at least 0.95 times the value of the resistors, and the lower value is at most 1.1 times it. The other 214 results are NOT CHECKED. With all squares, each ladder has a density.

With all squares, 67 of 78 drawings with spokes, 70 of 79 star points and 75 of 79 pairs of pours have a density. So 10 % of these drawings are NOT CHECKED. The main cause is the edge tolerance: with all squares, each of the 477 drawings without a tolerance has a density. With a tolerance of less than 1/10 of the width of the bridge, 205 of 206 drawings have one, and with more than 1/4, 9 of 158. So give the real edge tolerance and not a larger one.

For tracks that can be narrower than their squares, 860 random drawings have a comparison with the number of squares. A track of 0.01 to 0.3 mm goes from pad to pad beside a wide way of the same net. Half of the first 660 drawings have a limit for the number of squares. In 260 drawings, a long track is in series with the two ways. 560 ranges contain the exact density for each place of the edges in the tolerance, and 1 range starts 0.2 % above it. 264 drawings are NOT CHECKED, because the squares are too large for the track. The upper value of a range is up to 4.1 times the lower one. In the other 35 drawings, another place can have the highest density, so there is no exact value.

We also compared the solver with itself in smaller squares. This shows only the effect of the size of the squares. We made 201 random drawings of turned tracks with 2 to 5 bends and calculated them with a target of 20 %, 4 % and 0.4 %. Three of them have no finest solution. In all 396 comparisons of the others, the range contains the middle value of the finest solution. We also made 390 drawings with 3 to 6 steps and slits, 0.08 to 2 mm wide, in the edge of a plane. They have a window of 0.05 mm and targets of 30 %, 20 %, 10 % and 1 %. In all 1170 comparisons, the range contains the middle value of the finest solution.

For the voltage drop, 60 random winding tracks have a comparison with an exact answer: the squares of the straight parts, and 0.5589 squares for each corner. They have 2 to 5 arms, with a distance of 0.08 to 1.5 times the width of the track. All 120 ranges contain this answer. The widest range goes from 0.91 to 1.14 of it.

For the current in a hole, 200 random drawings have two equal holes, so each one has half of the current. 199 ranges contain this value, and 1 range starts 0.04 % above it. This range is an estimate.

## Published examples

The tests calculate each example with its printed input. Then they change one unit and check that the result does not match.

| Example | Printed | Calculated |
| --- | --- | --- |
| [TI SLYT273](https://www.ti.com/lit/pdf/slyt273): power plane with a source and loads, voltage at the load | 0.9929 V | 0.9934 to 0.9936 V |
| The same, four corners | 0.9952, 0.9939, 0.9991, 0.9966 V | 0.9958, 0.9945, 0.9992, 0.9970 V |
| [ROHM](https://techweb.rohm.com/?p=5048): track of 3 mm x 50 mm x 35 um at 25 degC | 8.17 mohm | 8.16 mohm |
| Ganssle and others, Embedded Hardware: Know It All (2008), appendix C, as quoted in the [specification](specs/2026-12-22-phase-2-pcb.md): track of 0.25 mm in 1 oz copper at 25 degC | 19 mohm for 1 cm | 19.5 mohm for 1 cm |
| [Chalmers, 2025](https://odr.chalmers.se/bitstreams/feaba1a8-7ebe-425c-ac44-2707e5485e9a/download), table 4.11: current density of 2 A in tracks of 0.5, 0.9 and 1.3 mm x 35 um | 114, 63.5, 44 A/mm2 | 106 to 128, 61 to 77, 42 to 56 A/mm2 |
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

- the resistance of a plated hole and the density in its plating: the test compares them with the formula for a tube,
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
- The current density is a mean in a square window. At a sharp inner corner it depends on the size of the window, so a limit must name the window. Use a window of at most 0.8 of the length of the shortest neck, and at most the distance between tracks.
- The rule of 300 degC uses the upper limit of the calculated temperature. A solution with a wide range can thus be NOT CHECKED although the board is colder. A smaller `target` or smaller tolerances can correct this.
- A check of the temperature does not find thermal vias that are just outside their pad but still in its copper. In the test, the pad then has 101 to 107 degC instead of 99 to 105 degC. Ticket #58 must find this fault in the drawing. The temperature check finds vias that are outside the copper: 119 to 130 degC with a limit of 115 degC.
- The coefficients for still air have an error of 25 %. The correlations for a vertical surface and for an upper side have a step at a Rayleigh number of 1e9 and 1e7. If the inputs contain the step, the range contains the values on both sides of it, and it is wider than necessary. For the lower side of a small board, the Rayleigh number is below the limit of the correlation, and the result is NOT CHECKED. Give a measured or an assumed coefficient.
- The heat from other boards, walls and moving air is not in the model.
- The solver does not find the current of each part. It uses the currents that you give. The highest one must be between 1 nA and 100 kA.
- The list of losses always has the full power. For the heat of a current it needs room for 1024 places or more.

## Work that waits

- Ticket #58 gives the real copper of a board. Until then, only the tests make drawings.
- The routed boards of ticket #66 are necessary for the last criteria of ticket #70: the seeded faults of O4 on a real board and the evaluation board (F4) in one automatic run. The tests here have a narrowed pour and moved thermal vias as drawings. The third fault of O4, a pair over a split plane, is for tickets #58 and #64.
- A command that uses the solver must put `CpSheetWork` in the shared storage for commands (`engine/src/command_storage.h`, which comes from Phase 1). A separate static object of this size can make the Windows program too large to start.
