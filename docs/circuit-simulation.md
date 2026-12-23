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
