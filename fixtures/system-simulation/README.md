# System simulation fixture

These files are synthetic and redistributable. They were written for Copperline and have the licence of the repository, GPL-3.0-or-later. They contain no private design data, no data of a manufacturer and no part of the Modelica Standard Library. The circuit is not a design for a real board.

| File | Purpose |
| --- | --- |
| `rails.circuit.json` | Circuit JSON: a 5 V regulator `U1`, a supervisor `U2` with a delay, a 3.3 V regulator `U3` and the connector `J2` for the loads |
| `brief.md` | The clauses that the requirements name |
| `requirements-modelled.json` | `PWR-01`, `PWR-02`, `PWR-03` and `SEQ-01`: each behaviour is in the model |
| `requirements.json` | The same requirements and `PROT-01`, a short circuit of the 5 V rail. The model leaves it out. |
| `RailSequence.mo` | The Modelica model. It uses no library and has no annotation. |
| `scenario-pass.json` | Each limit is met. |
| `scenario-partial.json` | The same tests with `requirements.json`. `PROT-01` has no result, so the check is not complete and must not pass. |
| `scenario-fail.json` | A known fault: the 3.3 V rail starts when the 5 V rail is at 1 V. `SEQ-01` must fail. |
| `recorded/` | Output of OpenModelica 1.28.0-dev.beta.2 for this model |

## Values by hand

The input is `vIn`, the load of the 5 V rail is `i` and the load of the 3.3 V rail is `j`.

| Value | Formula | Results |
| --- | --- | --- |
| 5 V rail, steady | 5 V + 0.002 (`vIn` - 24 V) - 0.05 ohm `i` | 4.95 V for 24 V and 1 A. From 4.896 V to 5.004 V in the corners. |
| 5 V rail, load step of 2 A from 1 A | 5 V - 0.05 ohm × 3 A - 0.1 ohm × 2 A | 4.65 V at 15 ms |
| 3.3 V rail, steady | 3.3 V - 0.1 ohm `j` | 3.25 V for 0.5 A. From 3.2 V to 3.3 V in the corners. |
| `SEQ-01`, correct | 2 ms + 0.5 ms × 3 / 3.25 | 2.4615 ms |
| `SEQ-01`, fault | 1 ms × (1 - 4.5) / (5 - 0.05 `i`) + 0.5 ms × 3 / 3.25 | -0.2455 ms for 1 A |

The 3.3 V rail is at 3 V between two samples, so a check gives an interval of 0.1 to 0.2 ms around the value of `SEQ-01`. `engine/tests/system_omc_cases.c` has these values. The test with OpenModelica and the test with the recorded files use them.

## Digests

`reviewed` in a scenario has the FNV-1a digest (64 bits) of the exact bytes of each file. After a change of a file, `unit_system_omc` fails and prints the correct entry:

```text
FAIL scenario-pass.json: "model": "fnv1a64:b67820e0bfabeea6"
```

Copy it to the scenario only after you reviewed the change. `.gitattributes` has `fixtures/** -text`, so Git keeps the line endings and the digests are the same on each platform.

## Recorded files

`engine/tests/stub_omc.c` acts as `omc` and as the compiled model, and copies these files. Thus the tests of the adapter need no OpenModelica. `index.txt` has the default of each parameter and, for each `run-<n>.csv`, the values that the run used. The stub refuses a run without a record.

The CSV files are the exact output of the model. In `RailSequence_init.xml`, the path of the private directory was removed and the time of the compile was replaced.

After a change of the model, record again with an installed OpenModelica and review the difference:

```sh
build/copperline-system-omc-real-tests fixtures/system-simulation --record
```

The program compares each value with the calculation by hand before it writes a file. If one value is different, it ends with an error and changes no recorded file.
