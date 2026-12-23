# Circuit simulation

`copperline simulate circuit` runs a reviewed test bench with ngspice on the netlist that KiCad exports from a project. It compares each measured value with the limits of a requirement. It does not change the project.

**A pass is not an approval.** It is evidence for the models of the bench. A model shows only what its author put into it. For example, an ideal amplifier says nothing about its current limit.

```sh
copperline simulate circuit <project> --bench <bench.json> --requirements <requirements.json> --output <new-directory>
```

| Exit | Meaning |
| ---: | --- |
| 0 | Each run has a measured value inside its limits, and each `ngspice:` method of the requirements has a test for each operating point. |
| 1 | Internal error or output error. |
| 2 | Invalid input: the bench does not agree with the design, the requirements or a model file, or a model file has a statement that is not permitted. |
| 3 | A value violates a limit, or a run has no result, for example without convergence or without a model. |
| 5, 6, 7 | Failure of a program, timeout, or missing installation. |

An exit of 0 from ngspice alone never gives a pass.

## Test bench

A bench is one JSON file with the schema `copperline.circuit-bench.v1`. It says what each part is for ngspice, and how to test the circuit. It never states a limit or the range of a condition: those are in the [requirements](requirements.md).

```json
{
  "schema": "copperline.circuit-bench.v1",
  "revision": "A",
  "ground": "J1.2",
  "assumptions": ["The supply has no resistance."],
  "models": [
    {"id": "follower", "file": "follower.lib", "hash": "fnv1a64:0123456789abcdef", "revision": "1"}
  ],
  "parts": [
    {"reference": "R1", "path": "/<root-uuid>/<symbol-uuid>", "kind": "resistor", "tolerance_percent": 1},
    {"reference": "U1", "path": "/<root-uuid>/<symbol-uuid>", "kind": "subcircuit", "model": "follower", "name": "FOLLOWER",
     "terminals": [
       {"pin": "3", "function": "+", "terminal": "INP"},
       {"pin": "2", "function": "-", "terminal": "INN"},
       {"pin": "8", "function": "NC", "terminal": null}
     ]},
    {"reference": "J1", "path": "/<root-uuid>/<symbol-uuid>", "kind": "omitted", "reason": "A connector without a load."}
  ],
  "tests": [
    {
      "id": "dc", "requirement": "DIV-01", "method": "ngspice:dc",
      "operating_points": ["nominal", "worst_case"],
      "analysis": {"type": "operating_point"},
      "temperature": {"condition": "ambient"},
      "stimuli": [
        {"name": "vin", "kind": "voltage_source", "plus": "J1.1", "minus": "ground", "value": {"condition": "input"}},
        {"name": "load", "kind": "current_load", "plus": "J1.3", "minus": "ground", "value": {"value": 1, "unit": "mA"}}
      ],
      "vary": ["R1"],
      "measure": {"function": "value", "voltage": {"plus": "J1.3", "minus": "ground"}}
    }
  ]
}
```

- A connection is `ground` or a pin: a reference and a physical pin number. Each reference must be in `parts`, because its `path` proves that it is still the same symbol after a new annotation.
- A value is a number with a unit, or `{"condition": "<name>"}` for a condition of the requirement. Each condition with a quantity must be used in the test.
- `operating_points` is optional. Without it, the test covers each operating point of the requirement.

### Parts

| `kind` | Model | `terminals` |
| --- | --- | --- |
| `resistor`, `capacitor`, `inductor` | The value of the symbol in the schematic. `tolerance_percent` is optional, from 0 to 50. | Not permitted. The part has two pins. |
| `diode` | A `.model` with the type D | `A` and `K` |
| `bjt` | A `.model` with the type NPN or PNP | `C`, `B` and `E` |
| `subcircuit` | A `.subckt` | Each terminal of the model by its name |
| `omitted` | None. `reason` is necessary. | Not permitted |

`terminals` has each physical pin of the part one time. `function` is the pin name that KiCad gives, and it is necessary if KiCad gives one. `terminal` is `null` for a pin that the model does not have. More than one pin can have the same terminal if all of them are on one net. Copperline puts the nets in the order of the model file, so the order in the bench has no effect.

A fitted part that shares a net with a simulated part, and that is not in `parts`, has no model. Then no run has a result, and the reason is `missing_model`. The ground net does not count for this rule. A part that is not fitted is left out.

### Stimuli and loads

| `kind` | Unit | Meaning |
| --- | --- | --- |
| `voltage_source` | V | `plus` is positive to `minus`. |
| `current_load` | A | A current from `plus` through the load to `minus`. |
| `resistor`, `capacitor` | ohm, F | A load |

A source can have `"step": {"from": …, "delay": …, "rise": …, "width": …}` for a transient. It starts at `from`, goes to `value` after `delay`, and goes back after `width` if there is one. `ac` is its amplitude for an AC analysis.

### Analysis and measurement

| `analysis.type` | Members | `measure.function` |
| --- | --- | --- |
| `operating_point` | None | `value` |
| `transient` | `stop`, `step` | `final`, `min`, `max`, `average`, `peak_to_peak`, `time_to`, `time_between` |
| `ac` | `start`, `stop`, `points_per_decade` | `amplitude_at`, `crossing_frequency` |

`measure` has `voltage` with `plus` and `minus`, or `current` with the name of a voltage source. The current is positive if the source delivers it.

| Function | Members | Value |
| --- | --- | --- |
| `final`, `min`, `max`, `average`, `peak_to_peak` | `start` and `stop`, optional | In this part of the time |
| `time_to` | `level`, `edge` (`rising` or `falling`), `start` optional | The time from `start` to the first crossing |
| `time_between` | `level`, `to_level`, `edge`, `start` optional | The time from the first crossing of `level` to the next one of `to_level` |
| `amplitude_at` | `at` | The amplitude at this frequency |
| `crossing_frequency` | `level`, `edge` | The first frequency at which the amplitude crosses `level` |

An analysis can have at most 100,000 points.

The settings of an analysis, the times of a measurement and the values of a `step` are fixed values. The value of a stimulus, `ac`, a level and the temperature can come from a condition. `step` is only for a transient, and `ac` only for an AC analysis, which needs one source with `ac`. A crossing between two points is on a straight line, and in an AC analysis on scales with logarithms. `time_to` finds no event if the signal is past the level at `start`.

## Models

A model file is in the directory of the bench or below it. `hash` is its reviewed content. A file with another hash is refused with `model_changed`, and the report has the hash that was found.

**ngspice runs commands that it finds in an input file, also in a comment that starts with `*#`.** Therefore no text of a model file goes to ngspice as it is. Copperline reads each statement, permits only the statements below, and writes them again without comments.

- Permitted: `.subckt`, `.ends`, `.model`, `.param` and `.func`. An element is permitted only in a subcircuit. The elements A, N, O, P, U and Y are refused.
- Refused: `.include`, `.lib`, `.control`, `.end`, `.global`, `.if`, `.params` and each other statement. Also a subcircuit in a subcircuit, the functions `POLY`, `TABLE`, `LAPLACE` and `VSWITCH`, each random function and the word `limit`, which gives a random value in ngspice, and a name that ends in `file`.
- The characters `"`, `\`, `$`, `#`, `@`, `[`, `]` and the backtick are refused outside a comment.
- All model files of a bench have one name space. The case of a name has no effect.

## Runs and evidence

The operating point `nominal` uses the nominal values of the parts. Each other point uses each combination of the ends of the conditions and of the tolerances in `vary`. For each combination, Copperline starts ngspice one time with a new input file, in batch mode and without the start files of the user (`-n`, a private `SPICE_SCRIPTS`, no `SPICE_LIB_DIR`). KiCad works on a private copy of the project.

The output directory is new and outside the project. It gets its name only when it is complete, also if a run fails. After an error of the command, it does not exist.

| File | Content |
| --- | --- |
| `report.json` | The report, equal to the output of the command. Schema `copperline.simulation.v1`. |
| `netlist.xml` | The netlist of KiCad. It has the time of the export, so its hash changes for each execution. The `design` input has the hash of the project files. |
| `run-NNN.cir`, `.raw`, `.log` | The input, the result and the log of one run |

The report has the hash of each input and each file, the nets and the pins of each terminal, the settings of each corner, the value and its margin. A value is rounded to a millionth of its unit. `netlist.xml` and the logs can have paths of the computer. The report has only the path of the output and of ngspice.

`not_checked` lists the limits of the evidence, for example `tolerance_not_varied` or `solver_version_not_tested`.

## A run without a pass

| `reason` | State | Cause |
| --- | --- | --- |
| `below_min`, `above_max` | `fail` | The value is outside the limit |
| `event_missing` | `fail` or `not_checked` | The event did not occur. It is a violation only if the simulated time is longer than the highest limit. |
| `missing_model` | `not_checked` | A part or a model has no definition |
| `unsupported` | `not_checked` | The value of a part cannot be read |
| `not_converged` | `not_checked` | The solver failed, the result has no point, or it ends before the end of the analysis |
| `invalid_value` | `not_checked` | A value is not a finite number |
| `timeout`, `output_limit` | `not_checked` | ngspice exceeded the time or the size |
| `tool_failure` | `not_checked` | Another error, or a damaged or absent result |
| `missing_coverage` | `not_checked` | A method or an operating point of the requirements has no test |

The result file decides first, and the log can only refuse a result. ngspice 42 can end with 0 and write a plausible value after each method of its solver failed. A log with `source stepping failed`, `timestep too small` or a similar text always gives `not_converged`. A failed gmin stepping alone does not, because a later method can find the result.

Common errors before a run: `other_part` (the reference is another symbol now), `other_function` and `unbound_pin` (the pins do not agree with KiCad), `unbound_condition`, `model_changed`, `unapproved_command`, `external_include`, `invalid_simulator` and `missing_simulator`.

## ngspice

Copperline is tested with ngspice 42. Another version gives a note. `COPPERLINE_NGSPICE` is the absolute path of the console program. Without it, Copperline looks in the absolute directories of `PATH`: for `ngspice`, and on Windows for `ngspice_con.exe`. `COPPERLINE_SIM_TIMEOUT_MS` is the time for one run, from 100 to 60000. The default is 10000.

## Limits

| Item | Limit |
| --- | ---: |
| Models, parts, tests | 32, 256 and 32 |
| Stimuli in a test, runs of a report | 16 and 256 |
| Conditions with a range, and parts in `vary`, for one test | 6 and 6 |
| The bench file | 256 KiB |
| One model file, all models | 256 KiB and 1 MiB |
| Points of one analysis | 100,000 |
| Time for all runs | 10 minutes |
| Result file, log | 32 MiB and 256 KiB |
| A resistor in `vary` | About 9.2 Mohm |
| `tolerance_percent` | 0 to 50, with 4 decimals at most |
| `reason` of an omitted part | 160 bytes |

- A resistor of 0 ohm is simulated as 1 mohm, with a note.
- A reference with a point cannot be in a bench.
- A test cannot vary a part that is not fitted.
- The corners are the ends of the ranges. A worst case between them is not found.
- There is no Monte Carlo, noise or temperature sweep, and no digital model.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_sim_result` | The corners, the comparison with the limits and the report |
| `unit_spice_data` | The filter of the models, the result file and the measurements |
| `unit_spice_bench` | The bench, the binding of the pins and the input of ngspice |
| `installed_simulate_circuit` | The command with recorded answers: each value, a violation, each failure of the program, each refused input |
| `installed_simulate_real` | KiCad 10.0.8 and ngspice: hand-calculated values, a violation, a missing model, two kinds of a circuit without a solution, and commands in model and start files that do not run |
| `fuzz_replay` | The modes `circuit-bench`, `spice-model` and `spice-raw` |

`COPPERLINE_REAL_NGSPICE_TESTS` is `AUTO`, `ON` or `OFF`. With `ON`, a missing ngspice or KiCad stops the configuration. The production job uses `ON`. The hand calculation is in [the fixture](../fixtures/simulation/README.md).
