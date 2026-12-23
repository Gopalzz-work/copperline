# Constraint fixtures

These files are synthetic. The parts, the process, the formula, the distances, the documents and the reviewer do not exist. The reviews are examples of the format and not approvals. **Do not use a number of these files for a real board.**

| File | Content |
|---|---|
| `board.circuit.json`, `board.plan.json`, `resistor.json` | A 24 V input, a fuse, a 5 V regulator, a motor driver, a logic part, a divider, a pair of data nets, and one sense sheet that is used two times. Each part has the record of a resistor, because only the pins are important here. |
| `requirements.json`, `board.rails.json` | The rail model. Its check passes. |
| `process.profile.json` | The process: copper, limits and price preferences. |
| `nominal.constraints.json` | The constraint model. Its check is complete and has no conflict. |

## Values calculated by hand

These values come from the statements of the models by hand calculation, and not from a report of the tool. The unit test and the installed case compare the tool with them.

### Current

| Net | Calculation | Current |
|---|---|---|
| `V5` | Logic 200 mA, three dividers 1 mA each | 0.203 A |
| `V24F` | Motor 4 A at the start, `V5` 0.203 A, regulator 5 mA | 4.208 A |
| `V24`, `GND` | The same current | 4.208 A |

### Width for the temperature rise

The synthetic formula is `I = k x rise^0.5 x area`, with the area in mil² and k = 0.05 for outer and 0.025 for inner layers. The rise is 16 K, so its root is 4. One mil² is 645.16 µm². The least thickness is 35 µm outside and 17 µm inside.

| Width | Calculation | Result |
|---|---|---|
| `POWER`, `RETURN`, outer | 4.208 / (0.05 x 4) = 21.04 mil², x 645.16 / 35 | 0.387834 mm |
| `RETURN`, inner | 4.208 / (0.025 x 4) = 42.08 mil², x 645.16 / 17 | 1.596961 mm |
| `LOGIC`, outer | 0.203 / 0.2 = 1.015 mil², x 645.16 / 35 | 0.018710 mm |
| `LOGIC`, inner | 0.203 / 0.1 = 2.03 mil², x 645.16 / 17 | 0.077040 mm |

### Width for the voltage drop

The conductor is at 50 + 16 = 66 °C. The resistivity is 17.2 x (1 + 0.0039 x 46) = 20.28568 nΩm.

| Width | Calculation | Result |
|---|---|---|
| `POWER`, `RETURN`, outer | 4.208 A x 20.28568 nΩm x 50 mm / (35 µm x 200 mV) | 0.609730 mm |
| `RETURN`, inner | The same with 17 µm | 1.255326 mm |
| `LOGIC`, outer | 0.203 A x 20.28568 nΩm x 100 mm / (35 µm x 50 mV) | 0.235314 mm |
| `LOGIC`, inner | The same with 17 µm | 0.484470 mm |

The class `RETURN` thus has its minimum from the voltage drop on the outer layers and from the temperature rise on the inner layers. `SIGNAL` and `PAIR` have the minimum of the process, 0.1 mm.

### Voltage differences

| Pair | Largest difference | Clearance | Creepage |
|---|---|---|---|
| `POWER` and each class | 26 V to 0 V | 0.2 mm (row up to 30 V) | 0.6 mm |
| All other pairs | 5.1 V to 0 V, or less | 0.1 mm (process; the table has 0.08 mm) | 0.12 mm |

### Via

The hole has the preferred diameter 0.3 mm. With two rings of 0.1 mm the least diameter is 0.5 mm, and this is above the limit of 0.45 mm. The preferred diameter is 0.6 mm.
