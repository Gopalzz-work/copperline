# Variation study fixtures

A study for `copperline simulate variation`. The design is `fixtures/schematic-check/project`, and the model is `fixtures/simulation/follower.lib`. The bench has only the test `dc` of `fixtures/simulation`. The distributions are examples, not data of real parts. All files are part of Copperline and have its license.

The tests copy `follower.lib` next to `bench.json`. `study.json` has no review: a test adds one with the digest of the report.

The output is 5 V x R202 / (R201 + R202). Expected values, calculated by hand:

| Item | Calculation | Value |
| --- | --- | --- |
| Nominal | 5 V x 10 / (10 + 10) | 2.5 V |
| R201 at `min`, 9.9 kohm | 5 V x 10 / (9.9 + 10) | 2.512563 V |
| R201 at `max`, 10.1 kohm | 5 V x 10 / (10.1 + 10) | 2.487562 V |
| R202 at `min`, 9.95 kohm | 5 V x 9.95 / (10 + 9.95) | 2.493734 V |
| R202 at `max`, 10.05 kohm | 5 V x 10.05 / (10 + 10.05) | 2.506234 V |
| Lower end of the yield, 30 of 30 samples | 0.025 ^ (1 / 30) | 0.884296 |
| Lower end of the yield, 100 of 100 samples | 0.025 ^ (1 / 100) | 0.963783 |

R201 has the larger change. With ngspice, each value is 25 uV lower, because the gain of the amplifier is 100000. The program `stub_divider.c` of the tests calculates the divider without the amplifier.

The highest corner of the bench is 2.5755 V. With a limit of 2.55 V, corners violate it, and no sample does. With a limit of 2.505 V, samples violate it too.
