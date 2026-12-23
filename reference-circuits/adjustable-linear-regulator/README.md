# Adjustable linear regulator

An example of a [reference circuit](../../docs/reference-circuits.md): a Texas Instruments LM317 in SOT-223 with a resistor divider. It is an original Copperline circuit file. It has only facts and citations of the data sheet, not its text or figures.

**No engineer has reviewed this circuit. The check reports `unreviewed_reference` until an engineer compares it with the data sheet and adds a `review`. Do not build it before that.**

```sh
copperline check reference reference-circuits/adjustable-linear-regulator/circuit.json
copperline check reference reference-circuits/adjustable-linear-regulator/example.json
```

Both commands return exit status 3. The review is the only open item of the example.

| File | Content |
| --- | --- |
| `circuit.json` | The pattern with its evidence: data sheet SLVS044Z, revised April 2025 |
| `example.json` | `REG1` makes 5 V at 100 mA and `REG2` makes 3.3 V at 50 mA, both from 12 V |
| `requirements.json`, `brief.md` | A synthetic brief with its requirements |
| `parts/` | The part records |

## Calculated results

| Value | `REG1` | `REG2` | Limit |
| --- | --- | --- | --- |
| Output voltage | 4.729 V to 5.352 V | 3.111 V to 3.495 V | 4.6 V to 5.4 V and 3.0 V to 3.6 V |
| Highest junction temperature | 111.5 degC | 89.0 degC | 125 degC |

## Limits of this example

- The records of the resistors, the capacitor and the diode are **synthetic**. The manufacturer `Copperline Test Parts` does not exist, and their `sha256` is a placeholder. Replace them with records of real parts.
- The record of the LM317 has the pins, ratings and package of the data sheet. Its body size is the maximum of the package outline, because the KiCad footprint has that outline. `check part` finds a verified match with the KiCad 10.0.9 libraries for each record in `parts/`. The test `installed_real_part_evidence` repeats this check.
- The thermal resistance is a data sheet value for a copper area. It does not apply to another board without an examination.
- The data sheet does not give a minimum for the current of the adjustment pin. The circuit uses 0.
