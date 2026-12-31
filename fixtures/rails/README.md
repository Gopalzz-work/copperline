# Rail check fixtures

These files are synthetic. The parts, the numbers, the documents and the reviewer do not exist. The reviews in the models are examples of the format and not approvals.

| File | Content |
|---|---|
| `board.circuit.json` | A host header, a 3.3 V regulator, a ferrite, a controller with three units, one sensor sheet that is used two times, two pull-ups, one capacitor, and `R9`, which is not fitted. |
| `board.plan.json`, `parts/` | The part records and the fitted parts. |
| `requirements.json` | `PWR-01` for the voltage of `V3V3`, `PWR-02` for the current of `V5`, `SEQ-01` for the start of `V3V3`, and `THM-01`, which the check cannot compare. The models exclude it with a reason. |
| `nominal.rails.json` | Each result is a pass. |
| `overload.rails.json` | The controller takes 280 mA continuous and 300 mA peak in the worst case. |
| `logic-mismatch.rails.json` | The host drives 1.7 V to 1.9 V. |
| `missing-rating.rails.json` | The sensor statement names a rating that has only an absolute maximum. |
| `back-power.rails.json` | The controller input accepts 0.3 V without a supply. |
| `sequence.rails.json` | The sensors must start before the logic, but the logic rail feeds them. |

## Values calculated by hand

These values come from the statements of the models by hand calculation, and not from a report of the tool. The unit test and the installed case compare the tool with them. All values are for the worst case.

### Current

| Rail | Continuous | Startup | Peak |
|---|---|---|---|
| `V3V3A`: two sensors | 2 x 12 mA = 24 mA | 2 x 20 mA = 40 mA | 2 x 30 mA = 60 mA |
| `V3V3`: controller, two pull-ups, `V3V3A` | 120 + 1.5 + 0.5 + 24 = 146 mA | 150 + 2 + 40 = 192 mA | 146 + the largest rise = 206 mA |
| `V5`: `V3V3` and 5 mA of the regulator | 151 mA | 197 mA | 211 mA |

A pull-up takes at most the highest supply voltage divided by its resistance: 3.366 V / 2.4 kohm = 1.4025 mA and 3.366 V / 10 kohm = 0.3366 mA. The models round these currents up to 1.5 mA and 0.5 mA.

The startup values do not contain the current that charges capacitors.

The rule of `V3V3` is one peak at a time. The rises are 60 mA for the controller and 60 - 24 = 36 mA for the sensors. The largest is 60 mA. If all peaks coincide, the peak is 180 + 2 + 60 = 242 mA.

| Capacity | Limit | Margin |
|---|---|---|
| Regulator, continuous | 300 mA | 154 mA |
| Regulator, startup | 350 mA | 158 mA |
| Regulator, peak | 350 mA | 144 mA |
| `PWR-02`, continuous | 250 mA | 99 mA |
| `PWR-01`, load of 200 mA against the capacity of 300 mA | 300 mA | 100 mA |

### Voltage

| Item | Calculation | Margin |
|---|---|---|
| Voltage of `V3V3A` | 3.234 - 0.02 V to 3.366 V = 3.214 V to 3.366 V | |
| Dropout of the regulator | 4.75 - 3.366 = 1.384 V, minimum 0.3 V | 1.084 V |
| Supply of the controller | 3.234 V to 3.366 V in 3.0 V to 3.6 V | 0.234 V |
| `PWR-01` | 3.234 V to 3.366 V in 3.135 V to 3.465 V | 0.099 V |

### Logic levels

| Item | Calculation | Margin |
|---|---|---|
| `HOST_TX` high | 2.4 V, minimum 0.7 x 3.366 = 2.3562 V | 0.0438 V |
| `HOST_TX` low | 0.4 V, maximum 0.3 x 3.234 = 0.9702 V | 0.5702 V |
| `HOST_TX` input limit | 3.3 V, maximum 3.234 + 0.3 = 3.534 V | 0.234 V |
| `HOST_TX` back power | 3.3 V, maximum 3.6 V | 0.3 V |
| `SDA` high | 3.234 - 0.1 = 3.134 V, minimum 0.7 x 3.366 = 2.3562 V at a sensor | 0.7778 V |
| `SDA` low | 0.4 V, maximum 0.3 x 3.214 = 0.9642 V at a sensor | 0.5642 V |
| `SDA` input limit | 3.366 V, maximum 3.214 + 0.3 = 3.514 V at a sensor | 0.148 V |
| `IRQ` high | 3.234 - 0.05 = 3.184 V, minimum 0.7 x 3.234 = 2.2638 V | 0.9202 V |
| `IRQ` low | 0.4 V, maximum 0.9702 V | 0.5702 V |
| `IRQ` input limit | 3.366 V, maximum 3.514 V at a sensor | 0.148 V |

`IRQ` has its pull-up and its receiver on one rail, so both have the same supply voltage at the same time. The lower end of the range gives the smallest margin. `SDA` has a receiver on another rail, so the two voltages are independent.

### Time

| Item | Calculation | Margin |
|---|---|---|
| `V5` before `V3V3` | earliest start 0.5 ms, minimum 0.1 ms | 0.4 ms |
| `SEQ-01` | latest start 2 ms, maximum 10 ms | 8 ms |

### Changed models

| Model | Result | Calculation |
|---|---|---|
| overload | `rail:V3V3/worst_case/continuous` | 280 + 2 + 24 = 306 mA, limit 300 mA, margin -6 mA |
| overload | `requirement:PWR-02/worst_case` | 306 + 5 = 311 mA, limit 250 mA, margin -61 mA |
| logic-mismatch | `logic_high:HOST_TX/worst_case` | 1.7 - 2.3562 = -0.6562 V |
| logic-mismatch | `logic_high:HOST_TX/nominal` | 1.7 - 0.7 x 3.3 = -0.61 V |
| missing-rating | `supply:sensors/c_u3/...` and `c_u4`, two cases each | no value: an absolute maximum is not an operating limit |
| back-power | `back_power:HOST_TX/...` | 0.3 - 3.3 = -3 V |
| sequence | `sequence:sensors-before-logic/...` | `V3V3A` starts up to 0.1 ms after `V3V3`, margin -0.1 ms |

A switching regulator with an efficiency of 0.9, an output of 146 mA at 3.366 V, an input of 4.75 V and 5 mA of its own current takes 146 x 3.366 / (4.75 x 0.9) + 5 = 119.95578947... mA. The tool rounds the demand up.
