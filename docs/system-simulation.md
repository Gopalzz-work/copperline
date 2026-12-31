# System simulation

`copperline simulate system` compares the behaviour of a reviewed Modelica model with the requirements of a design: rail voltages, start sequences and load steps. It runs an installed [OpenModelica](https://openmodelica.org).

**A pass is not a proof of the circuit.** It says that the abstract model meets the limits in the stated corners. See [What a pass does not prove](#what-a-pass-does-not-prove).

```sh
copperline simulate system <scenario.json> --output <new-directory>
```

The command reads the scenario, a Circuit JSON file, a requirements file and one Modelica file. It compiles the model one time and runs it for each corner of each operating point. It writes a new directory with the evidence, and the same report to the standard output. It never changes an input. There is no tool for it in the [MCP server](mcp-server.md).

| Exit | Meaning |
| ---: | --- |
| 0 | Each requirement in scope has a result in each corner, and each result is inside its limits. |
| 1 | Internal error or output error. |
| 2 | The scenario is refused, or it does not agree with the circuit, the requirements or the model. |
| 3 | A limit is not met, or the check is not complete. |
| 4 | The model uses a construct that Copperline does not permit. |
| 5 | OpenModelica cannot compile the model, or a program failed or gave too much output. |
| 6 | A program did not end before the time limit. |
| 7 | OpenModelica was not found, or a machine setting is not valid. |

If one run fails, the other runs continue, and the report has their results. If one run violates a limit, the exit status is 3 also when another run has a timeout or a failed program: the violation is proved. An exit status of 0 from OpenModelica alone never gives a pass.

## Evidence

The parent of the new directory must exist. The directory can be next to the inputs. A path that exists is refused with `destination_exists` before a program starts, also if it is an empty directory. The directory gets its name only when it is complete.

| File | Content |
| --- | --- |
| `report.json` | The report with the schema `copperline.simulation.v1`, with the same bytes as the standard output |
| `run-<n>.csv` | The exact values that OpenModelica wrote for run `n` of the report |

The same inputs, the same OpenModelica and the same arguments give the same bytes. The report has these parts:

- `verdict`: `pass`, `fail` or `incomplete`. `complete` is true if each run has a result.
- `solver`: the version text and the path of `omc`. `inputs`: the hash of each input, and the revision of the model.
- `ports` and `assumptions`: the statements of the scenario, with each fixed parameter and its source. The report shortens a long list of pins and tells how many pins are missing.
- `tests`: the limits of the requirement and, for each run, the values of the corner, the measured value, the margin to the nearest limit, the reason and the hash of the CSV file. Each item of `tests` has `measured_as`: a text of at most 255 bytes that says what the test measured. It has the kind, the port, and the window or the two events. It is `null` for a requirement without a test. `detail` of a run has the number of samples in the window, and it tells if an event was at the first sample. If the measured value of a failed `range` has only one end, that end is outside the limits, and `detail` has both ends.
- `not_checked`: the limits of this evidence, for example the output step. For each behaviour of `not_modelled`, it names the requirement that this check does not cover and the other methods of that requirement.
- `messages`: what OpenModelica said about the compile or the runs that failed.

A file with the role `partial_series` is from a run that stopped early. It helps to find the cause. It is not a result.

If the compile fails or has a timeout, the directory still has the report with the reason and the messages. There is no directory if an input is refused, if the compiled model does not agree with the scenario, if `omc` is not usable, or if a file cannot be written. If you stop the command, a private directory `copperline-simulation-*` can stay next to the output or in the directory for temporary files. The output never gets its name in this case.

## Scenario

A scenario is one JSON file with the schema `copperline.scenario/1`. A complete example is [`fixtures/system-simulation/scenario-partial.json`](../fixtures/system-simulation/scenario-partial.json).

| Member | Content |
| --- | --- |
| `name` | The name of the scenario. The report has it in the note `scenario_name`. |
| `circuit`, `requirements` | File names in the directory of the scenario. A link to a file outside this directory is refused. |
| `model` | `file`, the `name` of the model in the file, and its `revision` |
| `reviewed` | `by`, and the digests of the circuit, the requirements and the model that this person reviewed |
| `reference` | The net that is 0 V for each voltage |
| `ports` | Each measured variable of the model, with its unit, its net and its physical pins |
| `assumptions` | One or more statements that the model needs |
| `not_modelled` | Each behaviour that the model leaves out, with its requirement |
| `solver` | `stop` time, number of `intervals` and `tolerance`, a text without a sign from `"1e-12"` to `"1e-3"` |
| `tests` | One or more entries for each requirement and method |

Unknown, repeated and missing members are refused.

### Review

A digest is `fnv1a64:` and 16 hexadecimal digits of the FNV-1a hash of the exact bytes. If a file changed after the review, the command stops with `review_stale`. The message has the name of the file and its current digest. The digest finds accidents. It is not a signature: Copperline does not know who wrote the entry, and the report says that the review is stated, not verified.

### Ports

A port connects a variable of the model to the circuit. The net must exist, and each pin must be in that net. A component is a `source_component_id`, and a pin is its physical number. A port for a current has exactly one pin.

This connection is a statement of the reviewer. Copperline checks that the net and the pins exist. It cannot check that the equations describe the parts on that net.

### Tests

A test evaluates one requirement with one of its verification methods. The kind of the method is `simulation`, and its name starts with `openmodelica:`. The limits always come from the requirement, never from the scenario.

- `parameters` connects each quantity condition of the requirement to one parameter of the model. A range gives the corners: each combination of the lowest and the highest values. A corner says nothing about a value between the corners. If the behaviour is worse inside a range, add an operating point for it.
- A parameter can also have a fixed `value`. Then it needs a `source`, for example a table of a data sheet.
- `load_mode` states if the load is `continuous` or `peak`. An operating point with another mode is not covered by the test. The test can also evaluate a point that states no load mode, but only together with a point that has this load mode condition.
- The net of the measured port must be the `subject` of the requirement. A requirement for a `voltage_drop` accepts each voltage port on its net, so the reviewer must check that the variable is the drop.

One requirement and method can have more than one test, for example a test for the steady load and a test for the load step. Each test evaluates the operating points that have its load mode and its conditions, and all these tests together must cover the requirement. Two tests of the same operating point are refused with `duplicate_test`. In the report, each test has its own `id`: `test-<n>` for entry `n` of `tests`.

Each test must have at least one operating point, also if another test evaluates the same point. If not, its measure would go away without a message, so the scenario is refused:

- `unbound_condition`: the test fits an operating point, but it does not set or state one of its conditions. The message names the condition.
- `no_operating_point`: no operating point has the load mode and the conditions of the test. This is also the reason if the test has a `load_mode`, and none of the points that it evaluates has this load mode condition. If not, the stated mode would be ignored. Remove `load_mode` from such a test.

There is one exception. If a point has an open load mode, only the first test that fits has this point in the report. A later test for only this point is not in the report. The result is incomplete in each case, and the exit status is 3.

Each requirement with an `openmodelica:` method needs a result for each operating point. A point without a test has the reason `missing_coverage`, and a point with an open load mode has the reason `ambiguous_load_mode`. If no run can start, for example because each load mode is open, OpenModelica does not compile the model. The report then has the note `not_compiled`, and the exit status is 3.

A requirement in `not_modelled` has no result from this command. Its other methods decide what that means:

- The requirement has an `openmodelica:` method: its state is `not_checked`, and the exit status is 3. The design still needs this simulation with another model.
- The requirement has no `openmodelica:` method: it is not in `tests`, and the exit status can be 0. Another method must verify it, for example `bench:`.

In each case, a note in `not_checked` says that this check does not cover the requirement, and it names the other methods. Read these notes also after a pass.

### Measures

| `kind` | Result |
| --- | --- |
| `range` | The lowest and the highest sample in the window. Both must be inside the limits. The window needs samples of two different times. |
| `minimum`, `maximum` | The lowest or the highest sample |
| `final` | The last sample in the window. It is one sample, so it does not show what occurred before it. |
| `delay` | The time from the event `from` to the event `to`. Without `from`, the time from the start. |

A `range` needs samples of two different times in its window. For a requirement for `steady_state_voltage`, `minimum` and `maximum` also need this, because one moment does not show a steady state. If not, the reason is `insufficient_resolution`, and there is no result. Times with a difference of not more than 1 ps plus one part in 10^12 of the time are the same time: OpenModelica writes more than one sample at an event.

The measure must check each limit of the requirement. These tests are refused with `measure_mismatch`; use `range` for them:

- `maximum`, if the requirement has a minimum. For example, a rail at 0 V is below the maximum.
- `minimum`, if the requirement has a maximum.
- `final`, if the measurement of the requirement is `steady_state_voltage`.
- `final`, if the test evaluates the operating point `transient`. A dip that recovers before the last sample would pass. `minimum` or `maximum` is also possible here. A point with an open load mode is not refused, because it has no result.

For each other requirement, `final` compares only the last sample. The `detail` of the run states this.

`after` and `before` give the window in time since the start. A sample at an end of the window is in the window. OpenModelica rounds the time of a sample, so a difference of 1 ps plus one part in 10^12 of the time is permitted. A requirement for `steady_state_voltage` needs `after`. `rises_to` occurs at the first sample at or above the value, also if that is the first sample of the run. `falls_to` occurs at the first sample at or below the value after an earlier sample above it.

A delay is negative if the events have the wrong order. A requirement with only a maximum accepts each negative delay. To find a wrong order, state a minimum of 0 in the requirement. The report has the note `delay_without_minimum` for such a test.

**An event is known only between two samples.** It is later than the last sample before it and not later than the first sample after it. So a delay is an interval, not one number:

- Both ends inside the limits: pass.
- Both ends outside the same limit: fail.
- Each other case: `insufficient_resolution`, and no result. Use more `intervals`.

OpenModelica writes two samples for the same time at an event of the model, for example at a load step. Thus the value directly after the step is a sample. Between two samples, `range`, `minimum`, `maximum` and `final` can miss a short peak. A `delay` can miss a crossing that returns between two samples, so the event can be earlier than the report says. The report states the output step.

If the event `to` does not occur and the simulated time is already longer than the maximum, the test fails. If not, the reason is `event_missing`, and there is no result.

## Model

The model is one text file with at most 256 KiB. It is compiled to a program and runs on your computer, so Copperline permits only a part of the language. A model with one of these constructs is refused with exit status 4 before a program starts:

- `external`, `annotation`, `import` and `within`
- names of the libraries `Modelica`, `ModelicaServices`, `Complex` and `OpenModelica`. The model has all its equations itself.
- functions that print, stop the run, or read the file system
- the names of the functions that Copperline itself uses to control OpenModelica: `getErrorString`, `buildModel`, `cd`, `loadFile`, `getEnvironmentVar` and `setCommandLineOptions`. A function of the model with such a name can hide the function of OpenModelica. For example, a different `getErrorString` hides each warning of the compile. A variable also cannot have one of these names.
- identifiers in single quotation marks, and characters outside ASCII other than in comments and strings
- a carriage return without a line feed, because it can hide text from a reviewer

Give each connected variable and parameter a unit: `V`, `A`, `W`, `Ohm`, `F`, `H`, `Hz`, `s` or `degC`. The unit must agree with the port or the quantity. A parameter that changes the structure of the model, for example the size of an array or a branch with other equations, cannot change after the compile. This is also true for a parameter with `fixed=false` that an `initial equation` calculates. Copperline refuses it with `unsupported_variable`.

These names of parameters are refused with `reserved_parameter`, because some versions of OpenModelica read them as settings of the solver: `startTime`, `stopTime`, `stepSize`, `tolerance`, `solver`, `outputFormat` and `variableFilter`.

Give each state its start value, with `start` and `fixed=true`, for example `Real iL(unit="A", start=0, fixed=true)`, or give it an `initial equation`. Without this, OpenModelica assumes a value and gives only a warning. **Each warning of the compile stops the check with `compile_error`**, and `messages` has its text and the name of the variable.

### Isolation

The restriction of the language and these limits are not a sandbox of the operating system. Use only a model that you would also run without Copperline.

- `omc`, the C compiler and the model run without a shell, as your user. They can read what you can read.
- Each run has a private directory. `HOME` and the variables for temporary files point to it, and `OPENMODELICALIBRARY` points to an empty directory. The directory is removed at the end.
- The private directory and the output must not be in the libraries of an installed KiCad (`invalid_destination`). The command does not need KiCad. If the search for KiCad [is not complete](inspect-cli.md#commands-that-need-the-complete-search), it can miss a library, and then it does not stop.
- Copperline removes `MAKEFLAGS`, `GNUMAKEFLAGS`, `MAKEFILES`, `OMC_CFLAGS_OPTIMIZATION` and `OMC_LDFLAGS_LINK_TYPE` for these programs. It sets `LC_ALL=C` and an empty `LANGUAGE`, so that the messages are in English.
- Each program has a time limit, and all programs together have 10 minutes. A program gets only the rest of these 10 minutes if that is less. When less than 0.1 s is left, no program starts, and each run that is open has the reason `timeout`. A program can print 64 KiB, and a CSV file can have 16 MiB. When the CSV files of one report have more than 256 MiB, the next runs have the reason `output_limit`. Linux and Windows also limit the memory of a program. Linux limits the size of each file to 256 MiB.
- Copperline does not block the network. OpenModelica needs no network for this command. The hosted check runs its tests in a network namespace that has only a loopback device. It fails if the runner does not permit this.

## OpenModelica

Install the package `omc` from [openmodelica.org](https://openmodelica.org). It needs a C compiler and `make`. Copperline does not install or change it.

| Setting | Meaning |
| --- | --- |
| `COPPERLINE_OMC` | Absolute path of the program `omc`. If it is set and wrong, the command stops with `invalid_simulator`. |
| `PATH` | Without `COPPERLINE_OMC`, the first `omc` in an absolute directory of `PATH`. If there is none, the command stops with `missing_simulator`. |
| `COPPERLINE_SIM_TIMEOUT_MS` | Time limit of the compile and of each run, from 100 to 60000. The default for OpenModelica is 60000. |
| `OPENMODELICAHOME` | Copperline does not use or change it. OpenModelica reads it. |

The report has the exact version text of `omc`.

| Tested | Version |
| --- | --- |
| Linux x86-64, Ubuntu 24.04 | `v1.28.0-dev.beta.2+cmake`, package `1.28.0~dev.beta.2-1`, with the solver `ida` |
| Windows, macOS | Not tested with OpenModelica. The tests with the recorded output are made to run there too. |

The hosted check installs the current package of the `stable` repository of OpenModelica. This version is not pinned and can change, so a new version can make the check fail. `result.json` in its evidence has the exact version and the path of the tested `omc`.

Another version is not refused. Its messages can be different. Then a run has no result, because Copperline accepts only messages that it knows.

### When a run has a result

OpenModelica often reports a problem only in its text and ends with the status 0. So a step is good only under each of these conditions.

| Step | Condition |
| --- | --- |
| Compile | Status 0, no error and no warning in the text, the program and its list of variables exist, and the text names the list |
| Run | Status 0, one CSV file inside the limit, the line `The simulation finished successfully.`, and no other message than information |

One warning of a run is accepted: OpenModelica gives it for a parameter that is zero or near zero, for example a load of 0 A. Each other warning stops the result of the run.

| Reason | Example |
| --- | --- |
| `compile_error` | A syntax error, an unknown name, too few equations, or a warning, for example about a start value that OpenModelica assumed |
| `not_converged` | An assertion, a division by zero, a value outside `min` and `max` of the model, or a solver that stopped |
| `timeout` | A loop without an end, or too many events |
| `output_limit` | Too much text or too many values |
| `tool_failure` | A crash, no C compiler, a parameter that the program ignored, or an unknown message |
| `insufficient_resolution` | A limit is inside the interval of a delay, or the window of a `range` or of a steady state has samples of fewer than two different times |
| `invalid_value` | `nan`, a missing column, a window without a sample, if the reason is not `insufficient_resolution`, a cut line, or a series that ends before the stop time |

## What a pass does not prove

- The model is a simplification that a person wrote. The parts on the board can behave differently. Copperline does not compare the equations with a data sheet.
- Behaviour that the model leaves out has no result: for example inrush, ringing, noise, switching ripple, temperature, tolerances that no parameter has, and the layout of the board.
- Only the corners and the stated time were simulated.
- If the equations have more than one solution, OpenModelica selects one without a warning. The start values have an effect on this.
- The solver has a tolerance. A value very near to a limit needs a smaller tolerance or more margin.
- A pass does not replace a measurement on the bench or the [human approval](adr/0006-human-approval.md).

See [ADR 0008](adr/0008-simulation-evidence.md) for the reason why circuit tests and system scenarios are separate.

## Tests

| Test | Needs OpenModelica | Content |
| --- | --- | --- |
| `unit_system_omc` | No | The texts for `omc`, each rule for a result, and each step with a replacement for `omc` that has recorded output |
| `unit_system_sim` | No | The scenario, its binding, the filter of the model, the list of variables, the series and the measures |
| `unit_system_report` | No | The report of a scenario, and the result of a measured value |
| `installed_system_simulation` | No | The installed command with the same replacement: each exit status, each failure of a run and of the compile, refusals, and evidence that is complete or absent |
| `real_system_simulation` | Yes | The installed command with the three scenarios of the fixture, a compile error, an assumed start value and an assertion |
| `real_openmodelica` | Yes | The [fixture](../fixtures/system-simulation/README.md) against values by hand, and the silent failures of OpenModelica |
| `real_openmodelica_record` | Yes | A new recording of the fixture. A wrong model changes no recorded file. |

The three tests with OpenModelica exist only if CMake finds `omc`. `-DCOPPERLINE_REAL_OMC_TESTS=ON` makes a missing `omc` an error, and `OFF` removes the tests. `.github/checks/engine-simulate-system.sh` runs them and keeps the logs in `evidence/simulate-system`. It passes only if all three tests ran. With `--require-offline`, and always in GitHub Actions, it fails if it cannot remove the network. `engine-simulate-system-test.sh` proves these properties without OpenModelica.
