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
- A value is a number with a unit, or `{"condition": "<name>"}` for a condition of the requirement. A stimulus or the temperature must apply each condition with a quantity [in the measured time](#steps-and-the-measured-time). A level of the measurement does not apply it.
- `ground` is a pin on the net that is 0 V. A terminal of a simulated part must be on this net. If not, for example with a pin of an omitted part or with the terminal `null`, it is refused with `unconnected_ground`.
- Copperline cannot apply a `load_mode` condition: the bench must model that load. The report says so with the note `load_mode_not_simulated`.
- `operating_points` is optional. Without it, the test covers each operating point of the requirement.

### Parts

| `kind` | Model | `terminals` |
| --- | --- | --- |
| `resistor`, `capacitor`, `inductor` | [The value](#values) of the symbol in the schematic. `tolerance_percent` is optional, from 0 to 50. | Not permitted. The part has two pins. |
| `diode` | A `.model` with the type D | `A` and `K` |
| `bjt` | A `.model` with the type NPN or PNP | `C`, `B` and `E` |
| `subcircuit` | A `.subckt` | Each terminal of the model by its name |
| `omitted` | None. `reason` is necessary. | Not permitted |

`terminals` has each physical pin of the part one time. `function` is the pin name that KiCad gives, and it is necessary if KiCad gives one. `terminal` is `null` for a pin that the model does not have. More than one pin can have the same terminal if all of them are on one net. Copperline puts the nets in the order of the model file, so the order in the bench has no effect.

A reference of `R`, `C` or `L` and a number states the kind of the part. Another one of these three kinds is refused with `wrong_kind`, for example a resistor `C1`. The other kinds are permitted, for example a subcircuit for `L1`.

**Copperline cannot find each exchange of two pins.** It compares only names, and the case has no effect:

- A pin whose function is the name of a terminal of the model, for example `K` of a diode, must have this terminal. Another terminal, or `null`, is refused with `wrong_terminal`. `null` is permitted if another pin with the same function has the terminal, for example for the second unit of a package.
- Each other function says nothing to Copperline. It does not know that `+` is `INP`, so a bench that exchanges `+` and `-` is accepted, and it can pass. The note `pin_names_differ` has one text for each such part, with each pin, its function and its terminal: `2 '-' = INN, 3 '+' = INP`. A long list ends with `and others`, and `ports` in the report has all pins. After 16 parts, the note `pin_names_not_listed` has only the references.
- The note `ambiguous_pins` names a part in which pins with different terminals have the same function, or none, such as the two amplifiers of one package.

Compare the pins in these notes with the datasheet. Without this comparison, a pass does not show that the pins are correct.

A fitted part that shares a net with a simulated part, and that is not in `parts`, has no model. Then no run has a result, and the reason is `missing_model`. This includes the net of a pin with the terminal `null`. The ground net does not count for this rule. The note `open_pins` names each pin with the terminal `null` that has another fitted part on its net. A part that is not fitted is left out. If it is also not in `parts`, the note `not_fitted` names it.

### Values

The value of a resistor, capacitor or inductor is a number with an optional prefix and unit: `10k`, `4k7`, `4.7 uF`, `100nF`. If the value has a prefix or a unit, the text after a space, `/`, `, ` or the sign of a tolerance is a comment, as in `100nF 50V`, `10k/0402` or `10k±1%`. After a number alone, only a tolerance, a voltage and then a power are permitted: `10 ±5%`. Each port in the report has the value that Copperline read. Compare it with the schematic.

These values are `unsupported`, because their size is not certain:

- A digit after the first number and a space or a comma: `1 000` or `10 1%`. A fraction: `1/4`.
- Another text after a number alone: `10 ±5% k` or `100 / 10k`.
- A size as a part of the number: `0402` or `10k0402`.
- A capacitor or an inductor without a prefix and without a unit: `100`. Write `100nF`.
- A capacitor of 1 F or more, or an inductor of 1 H or more, without the unit. A value of 10,000 F or 10,000 H and more: `10MF`.
- A resistor of less than 1 mohm without the unit ohm: `100n`.
- A text that is not a value of this kind of part: `NTC`, or a value with the unit of another kind, such as `10uH` for a resistor.

### Stimuli and loads

| `kind` | Unit | Meaning |
| --- | --- | --- |
| `voltage_source` | V | `plus` is positive to `minus`. |
| `current_load` | A | A current from `plus` through the load to `minus`. |
| `resistor`, `capacitor` | ohm, F | A load |

Each end of a stimulus and of a measured voltage must be the ground, or a net with a terminal of a simulated part. Another net has no effect on the result, so it is refused with `unconnected_stimulus` or `unconnected_measurement`.

A voltage source is ideal, so nothing changes the voltage between its two nets. A load between them is refused with `unused_stimulus`, except in a test that measures the current of this source. A measurement of this voltage is refused with `measured_stimulus`. Copperline does not find the same effect through more than one source.

A source can have `"step": {"from": …, "delay": …, "rise": …, "width": …}` for a transient. It starts at `from`, goes to `value` after `delay` in the time `rise`, and goes back in the same time after `width` if there is one. `ac` is its amplitude for an AC analysis. In each run, at least one source must have an amplitude of more than 0. If not, the result is 0 at each frequency, and the test is refused with `missing_stimulus`.

### Steps and the measured time

A step that has no effect on the measured value is refused, because the report would show its conditions as tested. The measured time is:

| `measure.function` | From | To |
| --- | --- | --- |
| `final` | The end only | `measure.stop`, or `analysis.stop` without it |
| `min`, `max`, `average`, `peak_to_peak` | `measure.start`, or 0 | `measure.stop`, or `analysis.stop` without it |
| `time_to`, `time_between` | `measure.start`, or 0 | `analysis.stop` |

- `delay` + `rise` is before the end of the measured time. With `width`, `delay` + `rise` + `width` + `rise` is before it. Equal times are not sufficient. If not, the reason is `unused_step`. To measure during a pulse, leave out `width`.
- A step from a value to the same value is refused with `unused_step`. If a value comes from a condition with a range, one corner can have equal values.
- A condition must hold in a part of the measured time. The condition of `value` holds from the end of the rise to the start of the return. The condition of `from` holds to the start of the step, and again after the return. If not, the reason is `unbound_condition`. For the recovery after a pulse, set `measure.start` to the start of the return at the latest.
- `time_to` and `time_between` have an event, and the simulation shows only later when it is. If the event is before the `delay` of a step of the test, the run has no result, with the reason `invalid_value`.

This rule does not show that the circuit is settled. `min` and `max` also include the time before the step, if `measure.start` does not exclude it.

### Analysis and measurement

| `analysis.type` | Members | `measure.function` |
| --- | --- | --- |
| `operating_point` | None | `value` |
| `transient` | `stop`, `step` | `final`, `min`, `max`, `average`, `peak_to_peak`, `time_to`, `time_between` |
| `ac` | `start`, `stop`, `points_per_decade` | `amplitude_at`, `crossing_frequency` |

`measure` has `voltage` with `plus` and `minus`, or `current` with the name of a voltage source. The current is positive if the source delivers it.

| Function | Members | Value |
| --- | --- | --- |
| `final` | `stop`, optional | At this time |
| `min`, `max`, `average`, `peak_to_peak` | `start` and `stop`, optional | In this part of the time |
| `time_to` | `level`, `edge` (`rising` or `falling`), `start` optional | The time from `start` to the first crossing |
| `time_between` | `level`, `to_level`, `edge`, `start` optional | The time from the first crossing of `level` to the next one of `to_level` |
| `amplitude_at` | `at` | The amplitude at this frequency |
| `crossing_frequency` | `level`, `edge` | The first frequency at which the amplitude crosses `level` |

An analysis can have at most 100,000 points. An AC analysis has at least one step between `start` and `stop`, because ngspice never ends without one.

The settings of an analysis, the times of a measurement and the values of a `step` are fixed values. The value of a stimulus, `ac`, a level and the temperature can come from a condition. `step` is only for a transient, and `ac` only for an AC analysis, which needs one source with `ac`. A crossing between two points is on a straight line, and in an AC analysis on scales with logarithms. `time_to` finds no event if the signal is past the level at `start`. The levels of `time_between` have the order of the edge in each corner.

## Models

A model file is in the directory of the bench or below it. `hash` is its reviewed content. A file with another hash is refused with `model_changed`, and the report has the hash that was found.

**ngspice runs commands that it finds in an input file, also in a comment that starts with `*#`.** Therefore no text of a model file goes to ngspice as it is. Copperline reads each statement, permits only the statements below, and writes them again without comments.

- Permitted: `.subckt`, `.ends`, `.model`, `.param` and `.func`. An element is permitted only in a subcircuit. The elements A, N, O, P, U and Y are refused.
- Refused: `.include`, `.lib`, `.control`, `.end`, `.global`, `.if`, `.params` and each other statement. Also a subcircuit in a subcircuit, the functions `POLY`, `TABLE`, `LAPLACE` and `VSWITCH`, each random function and the word `limit`, which gives a random value in ngspice, and a name that ends in `file`.
- The characters `"`, `\`, `$`, `#`, `@`, `[`, `]` and the backtick are refused outside a comment.
- All model files of a bench have one name space. The case of a name has no effect. A second `.param` or `.func` with the same name is refused with `repeated_model`, also in another file, because ngspice silently uses the last one for all lines. The same is true for two models, parameters or functions with one name in a subcircuit. A name in a subcircuit can hide a global one, with the limits below.
- ngspice silently uses 1 mohm for a resistor of 0 ohm in a model.
- `level` is only one of the plain numbers of this table. Another number, an expression or a form such as `1.0` is `unsupported_model`.

| Type | `level` |
| --- | --- |
| `nmos`, `pmos` | 1, 2, 3, 6, 9 |
| `npn`, `pnp` | 1, 4, 9 |
| `njf`, `pjf` | 1, 2 |
| `d` | 1, 3 |
| Each other type | 1 |

The models BSIM3, BSIM4 and BSIMSOI are not in the table: ngspice 42 writes files such as `b3v33check.log` in the working directory for them, or it can write them. With the levels of the table, each type was run with ngspice 42 and wrote no file there, also with an unknown `version`. Copperline does not change the working directory of ngspice, so these files could overwrite a file of the project.

### Texts that ngspice changes silently

ngspice 42 ends with 0 and prints nothing for each text of these tables, but it uses another value or drops a part. Copperline refuses them with `malformed_model`, or with `repeated_model` for two meanings of one name. The message has the line and the defect.

| Numbers | ngspice uses |
| --- | --- |
| `1k5`, `1_000`, `1.5.3k`, `1k+500`, `rs=5,00`, `1k 5` | 1000, 1, 1.5, 1000, 5, and 5 |
| `0x10`, `1e` | 0, or a hexadecimal number in braces, and 1 |

A value is one number, one name of a parameter, or an expression in braces or quotation marks. **The value of R, C or L needs braces for a parameter: `R1 a b {rval}`, or `r=rval`.** For `R1 a b rval`, ngspice looks for a model with this name, so Copperline refuses the name of a parameter there. A number has digits, an optional exponent, and then only letters. The letters are the scale factor and a unit, so `10uF`, `1kohm`, `4.7K` and `2.5V` are permitted. **`M` is always milli and `MEG` is mega. `F` is femto and `A` is atto, also in `1F` and `1A`. `mil` is 25.4 µm.** This is the documented reading of ngspice, so Copperline does not refuse it. A parameter and a value in a call can also have an expression without braces and spaces, such as `g=2*3`.

| Expressions | Defect of ngspice |
| --- | --- |
| `2*-a`, `a>0 ? -b : 5`, `2*-3**2`, `!a^2` | The sign goes to another part. Write `2*(-a)`. |
| `a ? b ? 1 : 2 : 3` | The result is wrong. Write `a ? (b ? 1 : 2) : 3`. |
| `max(1,5,3)`, `sqrt 4`, `exp+3`, `(2,3)` | A part is dropped |
| `1mil` in an expression | It is 1 milli |
| `f(a==b)`, and `==` or `!=` in `.func` | The function gets another text or value |
| `k==3`, `k>3`, `floor(k)` in a source, for a parameter `k` | ngspice rounds `k`. Compare it in `.param`. |
| `1<v(a)<3`, `0==0>1` | A source takes `<` before `==`, and a parameter goes from the left. Write `0==(0>1)`. |
| `2**3**2`, `2^3^2` | It is 64, not 512. Write `2**(3**2)`. |
| `pwl(x,0,0,1,1)` in an expression | It continues in a straight line before the first point and after the last one, but the function of time `pwl` of a source holds its value |

**A list of `pwl()` in an expression needs a flat segment at each end.** The first two values are equal, and the last two values are equal: write `pwl(x,-1,0,0,0,1,1,2,1)` to hold 0 below 0 and 1 above 1. Copperline compares them as numbers, so `1m` and `0.001` are equal. If one of them is not a number, it compares the texts.

The rules for a sign, `? :` and `1mil` are only for the values before the simulation, not for an expression with `v()`, `i()`, `time`, `temper` or `hertz`. `x**y` and `x^y` use the absolute value of `x`, as the manual states. In a source, `pow(x,y)` also does. `pwr(x,y)` has two meanings: `pwr(-2,2)` is 4 for a parameter and -4 in a source. Copperline does not refuse these functions.

| Elements and models | ngspice |
| --- | --- |
| R, C, L, I or K without a value, or R, C or L with two | Uses 0 or one of them, or removes the element |
| `dc 5 dc 6`, two functions of time, a wrong number of values, or an odd list for `pwl` | Uses a part of them |
| A parameter two times, also with two names such as `vto` and `vt0` | Uses the last one |
| `C1 a b {v(a)}` | Reads a charge. Write `c=` or `q=`. |
| `temp`, `tc`, `ic` or a model for R, C or L with an expression of the simulation | Ignores it. `m`, `tc1` and `tc2` are permitted. |
| `.model d1 d(rs)`, `d(rs=5 00)`, or `m` in a model that is not a diode | Ignores it |
| Commas, brackets or a text after `)` in a `vdmos` model, or `pchan` in one of its values | Drops them, never ends, or changes the type |
| A fourth node for a transistor with a `vdmos` model that is not its source | Ignores it |
| `ic=5`, `icvds=1`, or `v1=1` of a line T | Uses it only with `uic`. See below. |
| `r=` or `td=` for `pulse`, `sin`, `exp`, `sffm` or `am` | Uses them only for `pwl` of a voltage source |
| `td=` with `f=` or `nl=` for a line T | Ignores `f` and `nl` |
| `m=` for B or E with a voltage | Multiplies the voltage |
| `distof1`, `distof2` | Uses them only for an analysis of distortion |

`D1 a k dmod 2` is refused, because ngspice 42 gives an error for it. Write `area=2`. A switch with two states, such as `on off`, is refused.

**Each run starts from the operating point.** Copperline writes each analysis without `uic`, so an initial condition has no effect. Only the number 0 is permitted, as in `ic=0`, because many models have it. Then the report has the note `initial_condition_unused` with the name of the model file. To start from another state, use a `step` of a stimulus.

**A source of a model has no amplitude for an AC analysis.** `ac 1` in a model adds to the measured value, so only `ac 0` is permitted. The bench states the amplitude.

These texts are permitted, and they do not have an effect in each analysis:

- `off` for a transistor or a diode, and `on` or `off` for a switch, are only where the solver starts.
- A source with `dc` and a function of time uses the function in a transient, and `dc` in the other analyses.
- `ac` of a resistor is its value only in an AC analysis.
- `temp` of an element is a fixed temperature. The temperature of the test has no effect on this element. `dtemp` is a difference to it.
- `w`, `l`, `lm`, `wm`, `lp` and `wp` of a diode have an effect only for a model with `level=3`. `w` and `l` of R and C have none if the element also has a value.
- Copperline has no analysis of noise, distortion or permitted maximum values. The parameters for them have no effect, such as `noisy`, `kf`, `af`, `bv_max` and `vce_max`.

| Names | ngspice |
| --- | --- |
| `g.x`, `+g`, `.g` or `1g` as a parameter or a function | Assigns `g`. A name has only letters, digits and `_`, and it does not start with a digit. |
| A function `max`, `abs`, `v`, `i`, `u`, or another one that ngspice has | Replaces its own function in all files |
| A parameter `time`, `temper`, `hertz`, `e`, `dc`, `ac`, `off`, or `pi` with another value | Uses its own value, or changes an element |
| A parameter with the name of a function, a model or a subcircuit | Replaces the name of the model in an element |
| A parameter of a subcircuit that hides a global one, if the subcircuit calls another one or a global function uses the name | Changes the global parameter there |
| A default value of `.subckt` that has the name of a `.param` in it | Uses the inner parameter |
| A subcircuit that calls itself | Has no end |

A call must have the number of nodes of its `.subckt`, and only parameters that this line has. This is also checked if the subcircuit is later in the file or in a later file. An argument such as `k={j}` is refused if the called subcircuit has its own `j` and the call has no `j={j}`, because ngspice uses the inner `j`. ngspice reports a name that no file defines, and the run has no result.

Copperline does not check that the times of `pwl` increase, or that a value is reasonable.

## Runs and evidence

The operating point `nominal` uses the nominal values of the parts. So `vary` in a test with only this point is refused with `unused_tolerance`. A resistor of 0 ohm in `vary` is refused with `invalid_tolerance`, because each corner has 1 mohm. Each other point uses each combination of the ends of the conditions and of the tolerances in `vary`. For each combination, Copperline starts ngspice one time with a new input file, in batch mode and without the start files of the user (`-n`, a private `SPICE_SCRIPTS`, no `SPICE_LIB_DIR`). KiCad works on a private copy of the project.

The output directory is new and outside the project. It gets its name only when it is complete, also if a run fails. After an error of the command, it does not exist.

| File | Content |
| --- | --- |
| `report.json` | The report, equal to the output of the command. Schema `copperline.simulation.v1`. |
| `netlist.xml` | The netlist of KiCad. It has the time of the export, so its hash changes for each execution. The `design` input has the hash of the project files. |
| `run-NNN.cir`, `.raw`, `.log` | The input, the result and the log of one run |

The report has the hash of each input and each file, the nets and the pins of each terminal, the settings of each corner, the value and its margin. A value is rounded to a millionth of its unit. `netlist.xml` and the logs can have paths of the computer. The report has only the path of the output and of ngspice.

Each item of `tests` has `measured_as`: a text of at most 255 bytes that says what the test measured. It is `null` if nothing states it, for example for a method without a test. It does not change the result. For ngspice, it has the function, the nets of the voltage or the source of the current, and the net of the ground:

- `value of the voltage from /OUT to GND. The ground is GND.`
- `value of the current that vin delivers at /IN. The ground is GND.`

Compare these nets with the requirement. A net name of more than 60 bytes has only its end, after `...`.

The margin of a violation is always negative, also if the value rounds to the limit.

`not_checked` lists the limits of the evidence:

| `code` | Meaning |
| --- | --- |
| `tolerance_not_varied` | A test keeps a part with a tolerance at its nominal value. |
| `tolerance_not_stated` | A resistor, capacitor or inductor has no tolerance in the bench, and a test has an operating point other than nominal. |
| `load_mode_not_simulated` | A requirement has a load mode. The bench must model it. |
| `ambiguous_pins` | KiCad gives the same function, or none, to pins with different terminals. |
| `pin_names_differ` | The function of a pin is not the name of its terminal. One note for each part, with the pins. |
| `pin_names_not_listed` | The same for the parts after the first 16, with their references only. |
| `open_pins` | A pin has no terminal of the model, and another fitted part is on its net. |
| `not_fitted` | A part on a simulated net is not fitted, and the bench does not state it. |
| `zero_resistance` | A resistor of 0 ohm has 1 mohm. |
| `initial_condition_unused` | These model files have `ic=0` or a similar parameter. It has no effect, because each run starts from the operating point. |
| `solver_version_not_tested` | The version of ngspice is not 42. |

## A run without a pass

| `reason` | State | Cause |
| --- | --- | --- |
| `below_min`, `above_max` | `fail` | The value is outside the limit |
| `event_missing` | `fail` or `not_checked` | The event did not occur. It is a violation only if the simulated time is longer than the highest limit. |
| `missing_model` | `not_checked` | A part or a model has no definition |
| `unsupported` | `not_checked` | The value of a part cannot be read, or ngspice did not use the model as it is written |
| `not_converged` | `not_checked` | The solver failed, the result has no point, or it ends before the end of the analysis |
| `invalid_value` | `not_checked` | A value is not a finite number, or the event of a time measurement is before a step of the test |
| `timeout`, `output_limit` | `not_checked` | ngspice exceeded the time or the size |
| `tool_failure` | `not_checked` | Another error, a damaged or absent result, or an absent log |
| `missing_coverage` | `not_checked` | A method or an operating point of the requirements has no test |

The result file decides first, and the log can only refuse a result. ngspice 42 can end with 0 and write a plausible value after each method of its solver failed. A log with `source stepping failed`, `timestep too small` or a similar text always gives `not_converged`. A failed gmin stepping alone does not, because a later method can find the result.

ngspice 42 also ends with 0 after it dropped or replaced a part of a model. A log with a text such as `- ignored`, `set to`, `limited to`, `reset to` or `not supported` always gives `unsupported`, and `detail` has the line. The usual fix is to remove a parameter that ngspice does not have from the model. A voltage source without a value is an ammeter, and its line does not refuse the result. The rows of the table `Initial Transient Solution` are not messages, because a node can have a name such as `removed`. A message between the rows is found.

`detail` has `(path)` in place of an absolute path. The rest of the line stays, also with a `/` such as in `w/l`.

Copperline must read the complete log. A run without a log, or with a log of more than 256 KiB, has no result.

Common errors before a run: `other_part` (the reference is another symbol now), `other_function` and `unbound_pin` (the pins do not agree with KiCad), `wrong_terminal`, `wrong_kind`, `unconnected_ground`, `unconnected_stimulus`, `unused_stimulus`, `unused_step`, `unbound_condition`, `model_changed`, `unapproved_command`, `external_include`, `temporary_in_project`, `invalid_simulator` and `missing_simulator`.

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
| Elements of one subcircuit, with the subcircuits that it calls | 20,000 |
| Elements of the circuit, with those in its models | 100,000 |
| Parameters and functions of all models, with the models, the calls and the arguments in their subcircuits | 4,096 |
| Time for all runs | 10 minutes. The last run gets only the rest of this time. |
| Result file, log | 32 MiB and 256 KiB |
| A resistor in `vary` | About 9.2 Mohm |
| `tolerance_percent` | 0 to 50, with 4 decimals at most |
| `reason` of an omitted part | 160 bytes |

- **The limit for the memory of ngspice is high.** It is 4,095 MiB on Linux and Windows, as for KiCad, and macOS has none. The limits of the elements prevent the usual cause: a few subcircuits that call each other two times made ngspice use 1.8 GB in 8 seconds. Another model can still need much memory.
- A resistor of 0 ohm is simulated as 1 mohm, with a note.
- A reference with a point cannot be in a bench.
- A test cannot vary a part that is not fitted.
- The corners are the ends of the ranges. A worst case between them is not found.
- This command has no random samples: see [variation study](variation-study.md). There is no noise or temperature sweep, and no digital model.

## Tests

| Test | Evidence |
| --- | --- |
| `unit_sim_result` | The corners, the comparison with the limits and the report |
| `unit_spice_data` | The filter of the models with the texts that ngspice changes silently, the result file and the measurements |
| `unit_spice_bench` | The bench, the times of the steps, the binding of the pins and the input of ngspice |
| `installed_simulate_circuit` | The command with recorded answers: each value, a violation, each failure of the program, each refused input |
| `installed_simulate_real` | The tested KiCad and ngspice 42: hand-calculated values, a violation, a missing model, two kinds of a circuit without a solution, an initial condition of 0, `pwl()` with flat ends, models that ngspice changes, forms of the models of manufacturers, commands in model and start files that do not run, and each permitted `level` without a new file in the project |
| `fuzz_replay` | The modes `circuit-bench`, `spice-model` and `spice-raw` |

`COPPERLINE_REAL_NGSPICE_TESTS` is `AUTO`, `ON` or `OFF`. The test needs ngspice 42 and the tested KiCad. With `ON`, a missing program or another version stops the configuration. With `AUTO`, the configuration states it and leaves the test out. The production job uses `ON`. The hand calculation is in [the fixture](../fixtures/simulation/README.md).
