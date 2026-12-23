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
| `min`, `max` | The bounds. `min` is above 0 and below `max`, `nominal` is between them, and both are inside the tolerance of the bench. If not, the corners do not have the full range, and the study is refused with `bounds_outside_tolerance`. |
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

A pair that is not in `pairs` has the coefficient 0. A coefficient is above -1 and below 1 and not 0. It is the correlation of the normal scores (a Gaussian copula), and each parameter keeps its own distribution. A set of coefficients that no distribution can have is refused with `invalid_correlation`.

### Review

The review is as in the rail check. Run the study without `review`. The report has the digest. A person examines the study and adds the name, the date and the digest. The digest is of all members except `review`; the layout of the file has no effect. After a change, the review is `stale`. A digest is not a signature, and an agent must not write a review for a person.

## What runs

1. Each corner of each test of the bench, as with `simulate circuit`.
2. The nominal circuit at the conditions of the study.
3. Each parameter at `min` and at `max`, with all other parameters at their nominal value.
4. The samples.

Each simulation is one start of ngspice. The time for all of them is 10 minutes.

The generator is `splitmix64-counter-1`. Each number depends only on the seed, the number of the sample and the position of the parameter. Thus a study with more runs starts with the same samples.

### No result

**A sample without a value stays in the report.** It is counted, it is never replaced with a new sample, and it is not a pass. The study is then not complete.

### Cancel

Press Ctrl+C, or send SIGTERM on Linux and macOS. The study stops after the current simulation and publishes the results that it has, with the status `cancelled`. The other samples are `not_run`. After 10 minutes, the same occurs with `time_limit`. Such a study is not complete, it has no yield, and it does not pass. A second signal ends the program at once without an output directory.

## Report

The output directory has the files of [`simulate circuit`](circuit-simulation.md#runs-and-evidence) for the corners, and these:

| File | Content |
| --- | --- |
| `variation.json` | The report, equal to the output of the command. Schema `copperline.variation-report.v1`. |
| `samples.csv` | The parameters, the state, the reason, the value and the margin of each sample |

There are no ngspice files of the single samples. The table has all values to make them again.

| Member | Content |
| --- | --- |
| `ok`, `complete`, `verdict` | `verdict` is `pass`, `fail` or `incomplete`. A pass means only that the corners and all samples are inside the limits. |
| `status` | `complete`, `cancelled`, `time_limit` or `not_run` |
| `review` | Always `not_verified` |
| `study` | The study, its digest and the state of its review: `missing`, `stale` or `current` |
| `identity` | What a replay compares: the hashes of the study, the bench, the requirements, the models and the design, and the versions of ngspice, the generator and Copperline |
| `corners` | The verdict of the corners and the number of runs, violations and runs without a result |
| `nominal` | The nominal result |
| `sensitivity` | One item for each parameter, the largest change first |
| `samples` | The numbers `requested`, `run`, `passed`, `violated`, `without_value` and `not_run`, the number for each `reason`, and the first 16 samples that did not pass |
| `measured`, `margin` | Minimum, maximum, mean, standard deviation, percentiles 1, 5, 50, 95 and 99, and a histogram with 20 bins. `count` is the number of samples with a value. |
| `yield` | See below, or `null` with `yield_reason` |
| `required_methods` | Each verification method that is not a simulation |
| `replay` | The comparison with the earlier study, or `null` |
| `not_checked` | The limits of the study |
| `inputs`, `solver` | The same as in the report of the simulation |

`change` is the measured value at `max` less that at `min`. A parameter with a missing value has no rank. The sensitivity changes one parameter at a time: it does not show an effect of two parameters together, or an extreme between the bounds.

### Yield

`estimate` is the number of passed samples divided by the number of all samples. `low` and `high` are the exact 95 percent interval of Clopper and Pearson. A sample without a value could be a pass or a violation, so `low` counts it as a violation and `high` as a pass. 100 of 100 passed samples show only a yield of more than 96.3 percent.

There is no yield, and `yield_reason` says why, if the study is `cancelled`, has the `time_limit`, or is `unreviewed`. The yield is about the stated distributions and the models of the bench, not about real parts. It never changes `verdict`.

## Replay

`--replay <directory>` names the output directory of an earlier study. Copperline runs the study again and compares it with `samples.csv` there. The members of `identity` must be equal. If not, the command stops with `replay_input_changed` before the first simulation and names the member. The same seed, inputs and versions give the same parameters. A measured value can have a small difference on another computer, so `replay_tolerance` limits it.

A sample is different if a parameter differs by more than two millionths of its unit, if the state or the reason is not the same, or if the measured value differs by more than the tolerance. `state` is `equal`, `different`, or `incomplete` if one of the two studies has not run all samples.
