# Board calculations

Copperline calculates the impedance of a trace, the width for a target impedance, the inductance and capacitance of a via, and the position of the return current. Each result has a value, a unit, the model, an error range, the valid range and a state. The calculators are C functions. No command uses them yet.

| Question | Section |
| --- | --- |
| What does a result tell me? | [Results](#results) |
| How accurate is an impedance? | [Impedance of a trace](#impedance-of-a-trace) |
| How do I get a trace width? | [Width for an impedance](#width-for-an-impedance) |
| How accurate are the values of a via? | [Via](#via) |
| Where does the return current flow? | [Return current](#return-current) |
| How do we know that the calculators are correct? | [Evidence](#evidence) |
| What does not work yet? | [Not included](#not-included) |

## Results

All calculators use [`calc.h`](../engine/src/calc.h).

- **State.** A result is calculated or NOT CHECKED. A result that is NOT CHECKED has a reason and names the input.
- **Error range.** The range from `low` to `high` is not always symmetrical. The model says what the range includes and what it does not include.
- **Valid range.** An input outside the range of the model gives NOT CHECKED, with the range and the input.
- **Verdict.** A value passes a limit only if its full error range is inside the limit. If the limit is inside the error range, the verdict is undecided. Report it as NOT CHECKED.
- **Missing input.** If only the frequencies are missing, the result keeps a value as a guide. It never passes a limit.

Lengths are whole nanometres. All other values are in units without a prefix, such as ohm, henry and hertz. `cp_calc_quantity` reads a number with a unit, such as `mil` or `nH`.

## Impedance of a trace

`cp_field_line` in [`calc_field.h`](../engine/src/calc_field.h) calculates one trace or a pair of equal traces. A pair has a differential and a common impedance. The result also has the delay for each metre.

The cross section can have:

- a trace on an outer or an inner layer, with inclined sides
- as many as 8 dielectric layers on each side
- solder mask on an outer trace
- resin with its own permittivity beside an inner trace
- ground copper on both sides on the same layer

### Model

The calculation solves the static field of the cross section two times on one grid. The first solution uses the potential and gives a capacitance that is not too low. The second uses the flux and gives a capacitance that is not too high. The difference between the two is the error of the grid. A third solution in air gives the inductance.

Two effects depend on the frequency, so the lowest and the highest frequency of the signal are inputs:

- **Skin effect.** At a low frequency the current goes deeper into the copper and the impedance increases. Wheeler's rule gives the increase: move each copper surface back by half of the skin depth.
- **Dispersion.** At a high frequency the field is not the static one. The error range includes size^1.5, with the size of the cross section in wavelengths. The [separate calculations](#separate-calculations) of the full field stay below this limit. At these frequencies the impedance has more than one definition. This one uses the power and the current.

The size of the cross section is the sum of these lengths, in wavelengths of the highest permittivity:

- the width of the trace, or for the common impedance both widths and the gap
- two times the height above the lower plane
- the thickness of the trace and of the solder mask
- the height of the layers above an inner trace

### Error and valid range

| Part of the error | Size |
| --- | --- |
| Grid | Usually below ± 0.5 %. Above ± 1.5 % the result is NOT CHECKED. |
| Skin effect | Only increases the impedance, by 5 % or less. |
| Dispersion | 3.2 % or less. 0 if one dielectric fills the space between two planes. |

| Input | Valid range |
| --- | --- |
| Widths, thicknesses and gaps | 1 µm to 10 mm |
| All dielectric layers and the solder mask together | 10 mm or less |
| Relative permittivity | 1 to 20 |
| Highest permittivity of a dielectric divided by the lowest | 3 or less. The air above an outer trace does not count, but a layer of air in the stackup does. |
| Difference between the two face widths | 2 × the thickness of the trace or less |
| Skin depth at the lowest frequency | A third of the smallest side of the trace or less |
| Size of the cross section | 0.1 wavelengths or less |

For example, an outer trace is 0.39 mm wide, 35 µm thick and 0.2 mm above its plane, with a permittivity of 4.3. The calculation is valid from 32 MHz to 17.5 GHz. `band_low_hz` and `band_high_hz` give this band. If the input has no frequency, `band_low_hz` is an estimate. It can be a little too low (2 % in the worst case that we found), and then the calculator refuses that frequency. It can also be too high.

The error range does not include the tolerances of the board, losses, rough copper or the glass in the laminate. The fabricator controls the width, the thickness and the permittivity, so ask for a controlled impedance if the limit is tight. The model has solid planes. An edge, a slot or a split near the trace makes the result incorrect.

The model connects all ground copper. The real board needs vias for this:

- **Ground copper on the layer of the trace:** put vias to the plane along its edge, not farther than 3 heights of the trace from the edge.
- **Two planes with different dielectrics between them:** connect the planes with vias on both sides, not farther from the trace than 3 times the distance between the planes. If the gap of a pair is more than 8 times that distance, also put vias between its traces.

Without these vias the impedance at a high frequency is incorrect, and the error range does not include it. For example, the impedance of a trace with ground copper changes by 5 % at 10 GHz if the vias are 5 mm away, and by much more at 7 mm.

Solder mask fills a gap that is less than two times its thickness. If the sides of the trace are inclined, the impedance has a step at that gap. With gaps of 20 µm to 80 µm and a mask permittivity of 3.8, the step for copper of 35 µm is usually 2 % to 6 %, and the largest one that we found is 10 %. It is smaller for thin copper. For copper of 70 µm the largest one that we found is 16 %. The error range does not include this step.

## Width for an impedance

`cp_field_width` in [`calc_field_width.h`](../engine/src/calc_field_width.h) finds the width for a target impedance and a tolerance. For a pair the target is the differential impedance, and the gap does not change.

| State | Meaning |
| --- | --- |
| FOUND | `width_nm` gives the target, or is the permitted width that is nearest to it. From `low_nm` to `high_nm` the impedance is within the tolerance, with its full error range. |
| NONE | No width in the search range gives the impedance. |
| NOT CHECKED | An input is missing or outside the range, or the error range is too wide for the tolerance. |

For example, a rectangular outer trace is 35 µm thick and 0.2 mm above its plane. The permittivity is 4.3 and the signal has frequencies from 200 MHz to 5 GHz. For 50 Ω ± 10 % the width is 0.359 mm. Widths from 0.314 mm to 0.424 mm are permitted.

## Via

`cp_via_inductance` and `cp_via_capacitance` are in [`calc_via.h`](../engine/src/calc_via.h). Both are static models. Use them only for a via that is short compared with the wavelength.

| Model | Use | Error range |
| --- | --- | --- |
| Inductance with a known return via | The nearest via that has the return current, between the same two planes | From 10 % below the value to about 15 % above it. A near return via has a wider range. |
| Inductance without a return via | The return path is not known | For a return via with the same diameter at 1.5 to 20 diameters. For a via of 1.6 mm × 0.41 mm: 0.55 to 2.72 nH for a value of 1.2 nH. |
| Capacitance | Pads and clearance holes | From 0.1 × the value to 1.4 × that of a cylinder in a deep hole. For the via in the [examples](#published-examples): 0.05 to 1.0 pF for a value of 0.53 pF. |

Both inductance models are for plated vias, where the current is in the wall. A solid via has more inductance at a low frequency.

The equation for the capacitance does not contain the number of planes. The real capacitance depends on it, so the range is wide. Use the value to compare vias, not as an accurate value.

## Return current

The functions in [`calc_return.h`](../engine/src/calc_return.h) give the share of the return current:

- `cp_return_plane`: in one of two planes. The nearer plane has more current.
- `cp_return_within`: in one plane, not farther than a distance from the centre of the trace.

The error range includes the position of the current in the trace and the resistance of the plane at the lowest frequency. The resistance makes the return current wider. If this effect is more than half of the height, the result is NOT CHECKED. For a plane of 35 µm at 0.2 mm, the lowest valid frequency is about 1.2 MHz.

## Evidence

### Published examples

[`test_calc_examples.c`](../engine/tests/test_calc_examples.c) runs each calculator on published examples. Then it changes one unit, for example from mm to mil. The first run must agree with the publication. The second must not agree.

| Example | Published | Calculated range | Source |
| --- | --- | --- | --- |
| Via 1.6 mm long and 0.41 mm wide | 1.2 nH | 0.55 to 2.72 nH, value 1.20 nH | Johnson and Graham 7.3 |
| Same board, 0.71 mm pad in a 1.27 mm hole | 0.53 pF | 0.05 to 1.01 pF, value 0.53 pF | Johnson and Graham 7.2 |
| 10 mil via, 40 mil between planes, return via at 20 mil and 120 mil | 0.54 and 1.41 nH, measured | 0.48 to 0.65 nH and 1.16 to 1.49 nH | [Johnson, newsletter 6.08](https://www.sigcon.com/Pubs/news/6_08.htm) |
| Return current within 1, 3 and 20 heights | 50 %, 80 % and 97 % | Values 50 %, 80 % and 97 % | Ott 10.6 |
| Return current in two planes, one three times farther away | 75 % and 25 % | Values 75 % and 25 % | Ott 10.6 |
| Outer trace, 600 µm wide, 635 µm high, permittivity 4.1 | 75.3 Ω | 72.6 to 77.3 Ω | [Steer 3.5](https://eng.libretexts.org/Bookshelves/Electrical_Engineering/Electronics/Microwave_and_RF_Design_II_-_Transmission_Lines_(Steer)/03%3A_Planar_Transmission_Lines/3.05%3A_Microstrip_Transmission_Lines) |
| Width for 75.3 Ω on the same board | 600 µm | 593 µm | Steer 3.5 |
| Inner trace, 0.5 mm wide, 1 mm between planes, permittivity 5.6 | 42.77 Ω ± 1 % | 41.8 to 42.2 Ω | [Steer 3.7](https://eng.libretexts.org/Bookshelves/Electrical_Engineering/Electronics/Microwave_and_RF_Design_II_-_Transmission_Lines_(Steer)/03%3A_Planar_Transmission_Lines/3.07%3A_Stripline) |
| Pair, 500 µm wide and high, 250 µm gap, permittivity 10 | 74 Ω differential, 29.5 Ω common | 71.9 to 75.2 Ω and 28.4 to 30.4 Ω | [Steer 5.6](https://eng.libretexts.org/Bookshelves/Electrical_Engineering/Electronics/Microwave_and_RF_Design_II_-_Transmission_Lines_(Steer)/05%3A_Coupled_Lines_and_Applications/5.06%3A_Formulas_for_Impedance_of_Coupled_Microstrip_Lines) |

The examples of Steer have a trace without thickness. The calculation uses 3.5 µm, which decreases the impedance by about 1 %. The test permits this difference.

These examples find incorrect equations and units. They do not prove accuracy on a real board. Test F4 of the [specification](specs/2026-12-22-phase-2-pcb.md) does that.

### Separate calculations

We wrote separate programs for these comparisons. They are not in the repository. The tests contain their results.

| Comparison | Result |
| --- | --- |
| Boundary elements, without a grid: 7 impedances of outer, inner, coated and paired traces | The largest difference is 0.09 %. |
| Eddy currents in the copper of an outer trace, 33 MHz to 5 GHz | The skin effect adds 2.88 % to 0.18 % to the impedance. The model gives 3.18 % to 0.26 %. |
| Eddy currents at 300 MHz: a pair and ground copper with a gap of 60 µm, and an inner trace | The skin effect adds 3.03 %, 3.01 % and 2.54 %. The model gives 3.05 %, 3.05 % and 2.59 %. |
| Full field up to a size of 0.1 wavelengths: a search for the largest dispersion of outer traces, traces with solder mask, pairs, and inner traces between connected planes. The traces are flat. | The impedance changes by 0.97 × size^1.5 or less, and the delay by 0.55 × size^1.5 or less. The model permits 1.00 × size^1.5. |
| Full field with ground copper on the layer of an outer trace | With vias at 1 and 3 heights from the edge, the impedance changes by 0.71 × size^1.5 or less. At 6 heights it can change by more than the model permits. The largest change was 15 %. |
| Eddy currents in a plane of 15 to 70 µm, 100 kHz to 1 GHz | The return current is in the range of the model. |
| Field of a via in cylinder coordinates, 1 to 20 planes | The capacitance is in the range of the model. |
| 720 random cross sections | All have a result. The largest grid error is ± 0.9 %. |

The tests also compare the solver with exact solutions: the edge of a wide trace between two planes (Cohn), and layers in series.

## Not included

- The choice of a stackup and the KiCad width rules. They need the edit operations of ticket T10.
- A trace that crosses a split in a plane (test O4). It needs the real copper from ticket T6.
- Voltage drop, current density and temperature. They are in ticket T18.
- Losses, crosstalk between different signals and the full impedance of a layer change.

## Sources

- H. Johnson and M. Graham, *High-Speed Digital Design*, 1993. H. Johnson, newsletters [6.04](https://www.sigcon.com/Pubs/news/6_04.htm) and [6.08](https://www.sigcon.com/Pubs/news/6_08.htm).
- H. Ott, *Electromagnetic Compatibility Engineering*, 2009.
- M. Steer, *Microwave and RF Design II*, on LibreTexts.
- H. Wheeler, "Formulas for the skin effect", 1942.
- M. Kirschning and R. Jansen, 1982 and 1984, with the equations as [Qucs](https://qucs.sourceforge.net/tech/node77.html) lists them.
- S. Cohn, "Problems in strip transmission lines", 1955.
- M. Ajiz and A. Jennings, "A robust incomplete Choleski conjugate gradient algorithm", 1984.
