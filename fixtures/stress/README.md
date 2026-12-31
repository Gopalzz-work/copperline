# Stress check fixtures

These files are synthetic. The parts, the numbers, the curves, the documents, the policy, the test standards and the reviewer do not exist. The reviews in the models are examples of the format and not approvals.

| File | Content |
|---|---|
| `board.circuit.json` | A connector, a surge clamp `D1`, a clamp `D2` on the signal `HOST_TX`, a transistor `Q1` for the polarity, a regulator with a feedback network, a ferrite, a controller, a sensor, a driver `U4` directly on `V5`, and passive parts. |
| `board.plan.json`, `parts/` | The part records and the fitted parts. |
| `requirements.json` | `PWR-01` with the ambient temperature of each operating case. |
| `board.rails.json` | The rail model. Its check passes. |
| `nominal.stress.json` | Each result is a pass or does not apply. |
| `derating.stress.json` | The ambient temperature goes up to 95 degC. |
| `no-thermal-data.stress.json` | `R4` has no curve, and the regulator has no thermal resistance. |
| `exposed-load.stress.json` | The driver `U4` survives only 6 V. |

```text
J1 VIN --+-- Q1 --+-- V5 --+-- U1 regulator -- V3V3 --+-- U2 controller
         |        |        |                          +-- FB1 -- V3V3A -- U3 sensor
         D1       |        U4 driver                  +-- R1, R2 feedback, R3 pull-up, C2
         |        +-- C1, R4
        GND
```

## Values calculated by hand

These values come from the statements of the models by hand calculation, and not from a report of the tool. The unit test and the installed case compare the tool with them. All values are for the worst case if the table does not say another case.

### Current

| Part | Calculation | Limit with the policy | Margin |
|---|---|---|---|
| Sensor through `FB1` | 20 mA peak | 0.2 A x 0.8 = 0.16 A | 0.14 A |
| Regulator `U1` | 120 + 20 + 0.5 = 140.5 mA peak | 0.3 A x 0.8 = 0.24 A | 0.0995 A |
| Connector `J1` | 140.5 + 5 + 100 + 18 = 263.5 mA peak | 1 A x 0.8 = 0.8 A | 0.5365 A |
| Transistor `Q1` | 263.5 mA peak. The curve falls from 2 A at 25 degC to 0 A at 150 degC, so it is 2 x (150 - 60) / 125 = 1.44 A at 60 degC. | 1.44 A x 0.8 = 1.152 A | 0.8885 A |

The continuous currents are 80 + 10 + 0.5 = 90.5 mA for `V3V3` and 90.5 + 5 + 100 + 18 = 213.5 mA for `V5`.

### Resistance

A resistor has three changes: tolerance, aging and temperature. The largest change of the temperature from 25 degC is 45 K at -20 degC to 60 degC, 70 K at -20 degC to 95 degC, and 0 K in the nominal case.

| Part | Lowest value in the worst case |
|---|---|
| `R4`, 300 ohm, 1 %, 0.5 %, 100 ppm/K | 300 x 0.99 x 0.995 x 0.9955 = 294.18521... ohm |

### Loss

| Item | Calculation | Limit | Margin |
|---|---|---|---|
| `R4`, nominal | 5.0 V x 5.0 V / (300 x 0.99 x 0.995) = 0.084598... W | 0.125 W x 0.8 = 0.1 W | 0.015402 W |
| `R4`, worst case | 5.25 V x 5.25 V / 294.18521 = 0.093691 W | 0.1 W | 0.006309 W |
| `R4`, up to 95 degC | 5.25 V x 5.25 V / (300 x 0.99 x 0.995 x 0.993) = 0.093927 W | 0.125 x (155 - 95) / (155 - 70) x 0.8 = 0.070588 W | -0.023339 W |

In `derating`, the loss of 93.9 mW is below the nominal rating of 125 mW and also below the rating with the policy, 100 mW. The curve permits only 88.2 mW at 95 degC, and the policy reduces that to 70.6 mW. So the part fails.

### Temperature

| Part | Calculation | Limit | Margin |
|---|---|---|---|
| Regulator | (5.25 - 3.15) V x 90.5 mA + 5.25 V x 5 mA = 0.2163 W, 60 + 0.2163 x 80 = 77.304 degC | 125 - 10 = 115 degC | 37.696 K |
| Transistor | 0.05 V x 213.5 mA = 0.010675 W, 60 + 0.010675 x 200 = 62.135 degC | 150 - 10 = 140 degC | 77.865 K |
| Controller | 60 + 0.276 x 60 = 76.56 degC | 115 degC | 38.44 K |

### Feedback network

The output is reference x (1 + R1 / R2). `R1` and `R2` have 0.5 %, 0.2 % and 50 ppm/K. With 45 K, the factors are 1.005 x 1.002 x 1.00225 and 0.995 x 0.998 x 0.99775.

| Corner | Calculation | Limit of the rail model | Margin |
|---|---|---|---|
| Highest | 0.775 x (1 + 3.3 x 1.0092757 / 0.9907757) = 3.380254 V | 3.45 V | 0.069746 V |
| Lowest | 0.765 x (1 + 3.3 x 0.9907757 / 1.0092757) = 3.243226 V | 3.15 V | 0.093226 V |

### Faults

| Fault | Way | Calculation | Margin |
|---|---|---|---|
| `input-reversed` | `VIN` has -5.25 V. `Q1` blocks up to -20 V. | -20 V against -5.25 V | 14.75 V |
| `input-reversed` | `Q1` lets -0.1 V through to `V5`. Each part on `V5` survives -0.3 V. | -0.3 V against -0.1 V | 0.2 V |
| `input-surge` | 48 V / 2 ohm = 24 A into `D1`, which takes 30 A | 30 - 24 A | 6 A |
| `input-surge` | `D1` holds 9.2 V. It goes through `Q1` to `V5`. | `U1` 12 V, `U4` 10 V | 2.8 V, 0.8 V |
| `host-esd` | 8 kV into `D2`, which takes 12 kV. `D2` holds -0.4 V to 5.5 V, and `U2` survives -0.5 V to 6 V. | -0.5 V against -0.4 V | 0.1 V |
| `regulator-return-open`, `feedback-open`, `regulator-short` | The regulator gives its input voltage. | `U2` and `U3` survive 6 V, and `V5` has 5.25 V | 0.75 V |
| `logic-rail-short` | The regulator limits the current to 450 mA. | 600 mA for the path | 150 mA |
| `controller-supply-open` | The host drives 3.4 V into the controller without a supply. | 3.6 V | 0.2 V |

In `exposed-load`, the regulator still survives the surge with a margin of 2.8 V. The driver `U4` is on the same net and survives 6 V, so 9.2 V gives a margin of -3.2 V. A check of only the regulator does not find this.
