# Variation study

`copperline simulate variation` shows how the reviewed variation of components changes one measurement of a [circuit simulation](circuit-simulation.md). It runs the corners of the bench, the nominal circuit, a sensitivity study and random samples (Monte Carlo) with ngspice.

**A study is not an approval, and it never replaces a limit.** The corners of the bench always run. If one of them fails or has no result, the study does not pass, whatever the samples show. The report also lists each verification method that is not a simulation, because it stays necessary.

```sh
copperline simulate variation <project> --study <study.json> --bench <bench.json> \
  --requirements <requirements.json> --output <new-directory> [--replay <earlier-directory>]
```

| Exit | Meaning |
| ---: | --- |
| 0 | The study is complete and reviewed, each corner passes, each sample has a value inside the limits, and the comparison with `--replay` finds no difference. |
| 1 | Internal error or output error. |
| 2 | Invalid input: the study, or an input of the [circuit simulation](circuit-simulation.md). No sample has run. |
| 3 | A corner or a sample violates a limit or has no result, the study is not complete or not reviewed, or the replay is different. |
| 5, 6, 7 | Failure of a program, timeout, or missing installation, before the samples. |

After an exit other than 0 and 3, there is no output directory. A timeout of ngspice in a corner or a sample gives exit 3, as in `simulate circuit`.

## Study

A study is one JSON file with the schema `copperline.variation-study.v1`. An unknown or repeated member is an error. The study has no limit of a measurement: that is in the requirements.

```json
{
  "schema": "copperline.variation-study.v1",
  "bench": "fnv1a64:0123456789abcdef",
  "test": "dc",
  "operating_point": "worst_case",
  "conditions": [
    {"name": "supply", "value": 5, "unit": "V"},
    {"name": "ambient", "value": 25, "unit": "degC"}
  ],
  "parameters": [
    {"component": "R201", "unit": "kohm", "nominal": 10, "min": 9.9, "max": 10.1,
     "distribution": {"kind": "normal", "mean": 10, "standard_deviation": 0.04},
     "evidence": "Measured lot of 200 parts, report 12"},
    {"component": "R202", "unit": "kohm", "nominal": 10, "min": 9.9, "max": 10.1,
     "distribution": {"kind": "uniform"}, "evidence": "Data sheet, tolerance F"}
  ],
  "correlation": {"assumption": "independent", "reason": "The parts come from different lots."},
  "seed": 42,
  "runs": 200,
  "replay_tolerance": {"value": 0.01, "unit": "mV"},
  "review": {"reviewer": "R. Example", "date": "2026-07-31", "digest": "fnv1a64:0123456789abcdef"}
}
```

Each member is necessary, except `review`. Without a current review, the study runs, but it does not pass and it has no yield.

| Member | Rule |
| --- | --- |
| `bench` | The hash of the bench file. Another bench is refused with `bench_changed`. |
| `test`, `operating_point` | A test of the bench, and an operating point that it covers. |
| `conditions` | One value for each condition of this operating point that has a quantity, inside its range. All samples use these values. |
| `parameters` | 1 to 16 resistors, capacitors or inductors that the bench simulates with a `tolerance_percent`. Each part in `vary` of the test must be here. A run has at most 18 settings, so the conditions and the parameters together are at most 18. |
| `nominal` | Equal to the value in the schematic. Another value is refused with `nominal_changed`. |
| `min`, `max` | The bounds. `min` is above 0 and below `max`, they have a distance of at least 0.001 of the unit, `nominal` is between them, and both are inside the tolerance of the bench. If not, the corners do not have the full range, and the study is refused with `bounds_outside_tolerance`. |
| `distribution` | `uniform`, or `normal` with a `mean` inside the bounds and a `standard_deviation` from 1/1000 to 10 times the distance of the bounds. A sample is never outside the bounds: the part of the normal distribution outside them is cut off, not moved to the bound. |
| `evidence` | Why this distribution and these bounds are right. |
| `correlation` | See below. |
| `seed` | An integer from 0 to 9007199254740991. |
| `runs` | The number of samples, from 1 to 1000. |
| `replay_tolerance` | The largest permitted difference of a measured value in a replay, with a unit of the measurement. 0 is permitted. |

### Correlation

A study must state its assumption, because it changes the result. For example, two resistors of one reel often change together, and then the voltage of a divider changes less.

- `{"assumption": "independent", "reason": "..."}`
- `{"assumption": "correlated", "reason": "...", "pairs": [{"between": ["R201", "R202"], "coefficient": 0.8}]}`

A pair that is not in `pairs` has the coefficient 0. A coefficient is above -1 and below 1 and not 0. It is the correlation of the normal scores (a Gaussian copula), and each parameter keeps its own distribution. A set of coefficients that no distribution can have is refused with `invalid_correlation`. So is a coefficient so near to 1 or -1 that two parameters are the same number.

### Review

The review is as in the rail check. Run the study without `review`. The report has the digest. A person examines the study and adds the name, the date and the digest. The digest is of all members except `review`; spaces and line ends have no effect, but another order of the members gives another digest. After a change, the review is `stale`. A digest is not a signature, and an agent must not write a review for a person.

## What runs

1. Each corner of each test of the bench, as with `simulate circuit`.
2. The nominal circuit at the conditions of the study.
3. Each parameter at `min` and at `max`, with all other parameters at their nominal value.
4. The samples.

Each simulation is one start of ngspice. The time for all of them is 10 minutes.

If the circuit cannot be simulated, for example without a model, nothing runs. Each item then has the reason, such as `missing_model`, and the study does not pass.

The generator is `splitmix64-counter-1`. Each number depends only on the seed, the number of the sample and the position of the parameter. Thus a study with more runs starts with the same samples.

### No result

**A sample without a value stays in the report.** It is counted, it is never replaced with a new sample, and it is not a pass. The study is then not complete. The reasons are those of the [circuit simulation](circuit-simulation.md#a-run-without-a-pass).

### Cancel

Press Ctrl+C, or send SIGTERM on Linux and macOS. The study stops after the current simulation and publishes the results that it has, with the status `cancelled`. The other samples are `not_run`. After 10 minutes, the same occurs with `time_limit`. Such a study is not complete, it has no yield, and it does not pass. The corners stop in the same way, and then no sample runs. A second signal of the same kind ends the program at once without an output directory. A private directory `copperline-simulation-*` can then stay in the directory for temporary files.

## Report

The output directory has the files of [`simulate circuit`](circuit-simulation.md#runs-and-evidence) for the corners, and these:

| File | Content |
| --- | --- |
| `variation.json` | The report, equal to the output of the command. Schema `copperline.variation-report.v1`. |
| `samples.csv` | The parameters, the state, the reason, the value and the margin of each sample |

There are no ngspice files of the single samples. The table has all values to make them again.

| Member | Content |
| --- | --- |
| `verdict` | `pass`, `fail` or `incomplete`. A pass means only that the corners, the nominal circuit, the sensitivity and all samples are inside the limits. One violation gives `fail`, also if the study is cancelled or not reviewed. |
| `ok` | True only for the verdict `pass` |
| `complete` | True if each corner and each simulation of the study has a result, also without a review |
| `summary`, `error` | A sentence for a person, and the error or `null`. After an error, the results are `null`. |
| `output` | The output directory |
| `status` | How the study ended: `complete`, `cancelled`, `time_limit` or `not_run`. It is also `complete` if some simulations have no result. |
| `review` | Always `not_verified` |
| `study` | The study, its digest and the state of its review: `missing`, `stale` or `current` |
| `identity` | What a replay compares: the hashes of the study, the bench, the requirements, the models and the design, and the versions of ngspice, the generator and Copperline |
| `test` | The test of the bench, its requirement, its method, its limits and what it measures |
| `corners` | The verdict of the corners and the number of runs, violations and runs without a result |
| `nominal` | The nominal result |
| `sensitivity` | One item for each parameter, the largest change first |
| `samples` | The numbers `requested`, `run`, `passed`, `violated`, `without_value` and `not_run`, the number for each `reason`, the first 16 samples that ran and did not pass (`not_passed`), and the hash of `samples.csv`. Each sample is in one of the last four numbers. |
| `measured`, `margin` | Minimum, maximum, mean, standard deviation, percentiles 1, 5, 50, 95 and 99, and a histogram with 20 bins. `count` is the number of samples with a value. All values have the smaller unit of the two limits. |
| `yield` | See below, or `null` with `yield_reason` |
| `required_methods` | Each verification method that is not a simulation |
| `replay` | The comparison with the earlier study, or `null` |
| `not_checked` | The limits of the study. See [Notes](#notes). |
| `inputs`, `solver` | The same as in the report of the simulation |

`change` is the measured value at `max` less that at `min`. A parameter with a missing value has no rank. The sensitivity changes one parameter at a time: it does not show an effect of two parameters together, or an extreme between the bounds.

### Yield

`estimate` is the number of passed samples divided by the number of all samples. `low` and `high` are the exact 95 percent interval of Clopper and Pearson. A sample without a value could be a pass or a violation, so `low` counts it as a violation and `high` as a pass. 100 of 100 passed samples show only a yield of more than 96.3 percent.

There is no yield, and `yield_reason` says why, if the study is `cancelled`, has the `time_limit`, or is `unreviewed`. The yield is about the stated distributions and the models of the bench, not about real parts. It never changes `verdict`.

## Replay

`--replay <directory>` names the output directory of an earlier study. Copperline runs the study again and compares it with `samples.csv` there. The members of `identity` must be equal. If not, the command stops with `replay_input_changed` before the first simulation and names the member. The same seed, inputs and versions give the same parameters. A measured value can have a small difference on another computer, so `replay_tolerance` limits it.

A sample is different if a parameter differs by more than two millionths of its unit, if the state or the reason is not the same, or if the measured value differs by more than the tolerance. `state` is `equal`, `different`, or `incomplete` if one of the two studies has not run all samples.

`identity` has no hash of the netlist and no version of KiCad, because KiCad writes the date and a path into the netlist. If another version of KiCad gives another circuit, the values are different.

## The file samples.csv

The first line has the identity. The next line has the names of the columns, and then there is one line for each requested sample:

```text
# copperline.variation-samples.v1 study=... bench=... requirements=... models=... design=... solver=ngspice%2042 generator=splitmix64-counter-1 engine=... requested=200 executed=200 parameters=2
sample,state,reason,measured,measured_unit,margin,margin_unit,R201[kohm],R202[kohm]
1,pass,none,2.504189,V,0.095811,V,9.977395,10.011085
2,not_checked,not_converged,,,,,10.063210,9.991002
```

Each number has six decimals and a point in each language. A missing value is empty. Each line ends with one line feed. In a name, each byte other than an ASCII letter, a digit, `.`, `:`, `_` or `-` is `%` and two hexadecimal digits. `--replay` accepts only a file in this form: another file is refused with `invalid_replay` and the number of the line. A changed number in a valid line is a difference.

## Errors

Each error has a `reason`, and its message names the member or the part. An error in the bench, the requirements or the project has the reason of the [circuit simulation](circuit-simulation.md).

| `reason` | Cause |
| --- | --- |
| `usage` | An argument is missing, repeated or unknown |
| `unreadable_study`, `unreadable_replay` | The file cannot be read |
| `malformed_json`, `malformed_member` | The file is not JSON, or a member has another type |
| `repeated_member`, `unknown_member`, `missing_member` | A member is there two times, has no meaning, or is absent |
| `unsupported_schema`, `unsupported_value` | Another schema, or a word that is not in the tables above |
| `missing_item`, `repeated_item` | An empty list, or a name that is there two times |
| `invalid_value`, `unknown_unit` | A number, a text, a date or a unit that is not permitted, for example 0 runs |
| `limit_exceeded` | More than 1000 runs, 16 parameters or 18 settings, or a text that is too long |
| `invalid_bounds` | The bounds are not in order, or `nominal` is not between them |
| `coarse_unit` | The bounds have fewer than 1000 steps of a millionth of the unit. Use a smaller unit. |
| `invalid_distribution` | `mean` or `standard_deviation` is out of its range |
| `invalid_correlation` | A pair or its coefficient is not permitted, or no distribution can have all coefficients |
| `bench_changed` | The bench has another hash |
| `unknown_test`, `unknown_operating_point` | The bench has no such test, or the test does not cover the operating point |
| `missing_condition`, `unknown_condition`, `condition_outside_range` | The conditions are not those of the operating point |
| `incompatible_unit` | A unit has another dimension than the condition, the part or the measurement |
| `unknown_component`, `unsupported_parameter` | The bench has no such part, or it is not a fitted resistor, capacitor or inductor with a value above 0 |
| `tolerance_not_stated`, `bounds_outside_tolerance` | The bench has no tolerance for the part, or a smaller one |
| `nominal_changed` | The schematic has another value |
| `missing_parameter` | The test varies a part that is not in the study |
| `invalid_replay` | `samples.csv` is not a file of Copperline |
| `replay_input_changed` | The earlier study has other inputs, another seed or other versions |
| `study_failed` | A defect of Copperline (exit 1) |

The check of the bench also runs with the conditions of the study. Thus a reason such as `unused_step` can occur if a condition removes the step of a source.

## Notes

`not_checked` always has the first five codes. The others occur only if there is something to name.

| `code` | Meaning |
| --- | --- |
| `models_only` | The values are from the models and the stated distributions, not from real parts. |
| `distributions_not_verified` | Copperline does not verify the distributions, the bounds and their evidence. |
| `correlation_not_verified` | The same for the correlation, or for the statement that there is none. |
| `one_parameter_at_a_time` | The sensitivity shows no effect of two parameters together. |
| `samples_without_files` | There are no files of ngspice for the simulations of the study. |
| `parts_not_varied` | Parts of the bench with a tolerance that keep their nominal value |
| `corners_not_run` | Parameters that the corners of this test do not vary |
| `bounds_inside_tolerance` | Parameters with bounds that are narrower than the tolerance in the bench |
| `conditions_fixed` | Conditions with a range that have one value in the study |
| `other_simulators` | Simulation methods that are not for ngspice. They stay necessary. |

## Tests

| Test | Evidence |
| --- | --- |
| `unit_vary_math` | The generator, the distributions, the correlation, the interval, the percentiles, the table and its comparison |
| `unit_vary_study` | Each refusal of a study, the digest, the limits, the ranks, the counts, the yield and the verdict |
| `installed_simulate_variation` | The command with a small program in place of ngspice: each value calculated again from the table, violations, samples without a value, cancel and signals, the time limit, reviews and replays |
| `installed_variation_real` | KiCad 10.0.8 and ngspice 42: 100 samples and the sensitivity against the formula of a divider, a replay, a violation and correlated parts |
| `fuzz_replay` | The modes `variation-study` and `variation-samples` |

The [fixture](../fixtures/variation/README.md) has the calculation by hand.
