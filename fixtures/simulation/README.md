# Circuit simulation fixtures

A test bench for `copperline simulate circuit`. The design is `fixtures/schematic-check/project`: two dividers of 10 kohm and one dual amplifier as two followers. The model `follower.lib` is written by hand. It is not the model of a real part. All files are part of Copperline and have its license.

The order of the terminals in the model is not the order of the pins. Thus a wrong order of the nets gives a wrong value.

Expected values, calculated by hand. The gain of 100000 changes them by 0.001 percent.

| Test | Calculation | Value |
| --- | --- | --- |
| `dc`, nominal | 5 V x 10 / (10 + 10) | 2.5 V |
| `dc`, lowest corner | 4.9 V x 9.9 / (9.9 + 10.1) | 2.4255 V |
| `dc`, highest corner | 5.1 V x 10.1 / (10.1 + 9.9) | 2.5755 V |
| `start` | 5 kohm x 100 nF x ln 10 = 1.1513 ms, and half of the 1 us of the edge | 1.1518 ms |
| `corner` | 1 / (2 x pi x 5 kohm x 100 nF) | 318.31 Hz |

- `requirements.json`: each value is inside the limits.
- `requirements-violation.json`: the highest limit of `dc` is 2.55 V, so the two corners with 5.1 V, a low R201 and a high R202 violate it. There is one for each temperature.
- `answers`: result files that ngspice 42 wrote for the runs of this bench. The stub of ngspice gives them in the tests that do not need ngspice.
