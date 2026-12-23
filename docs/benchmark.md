# Benchmark of lookups and previews

The benchmark measures the [fast lookups and previews](native-previews.md) and compares each answer with a full recomputation. The targets are the [performance budgets](architecture.md#performance-acceptance).

**Result:** all targets are met for the pinned project of 500 parts on the machine below. The two larger projects do not meet all of them. No sample failed, had a timeout or gave another answer, and no warm request started KiCad.

These times are only for local feedback. They do not include a check by KiCad, and a preview is not a verification.

## Results

p50 / p95 in milliseconds, end to end. For the warm rows, this is the time from the request to the complete answer of the MCP server.

| Operation | Target p95 | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: | ---: |
| Cold opening: a new process, first answer | 1,000 | 524 / 632 | 627 / 762 | 976 / 1,506 (not met) |
| Warm net lookup, six names | 10 | 2.6 / 5.9 | 13.9 / 25.7 (not met) | 36.3 / 188 (not met) |
| Warm lookup of `GND` | 10 | 2.4 / 4.1 | 12.4 / 16.5 (not met) | 25.5 / 30.4 (not met) |
| Warm value preview | 50 | 8.9 / 12.9 | 23.3 / 27.9 | 43.2 / 46.5 |
| Warm preview of a new block place | 200 | 20.0 / 34.9 | 53.2 / 56.1 | 55.3 / 64.1 |
| Lookup after another program changed one sheet | none | 10.0 / 14.9 | 25.6 / 36.8 | 46.4 / 59.8 |
| Failures / timeouts, all samples | 0 | 0 / 0 | 0 / 0 | 0 / 0 |

A name such as `N5` is a local label in each sheet. In the project of 5,000 parts it gives 70 nets, and this answer has a p50 of about 100 ms. A name with one net has a p50 of about 18 ms there.

**Tool time.** The same operation in one process, without the server and the transport:

| Operation | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: |
| Lookup of `N5` | 2.5 / 4.3 | 15.8 / 20.3 | 169 / 187 |
| Lookup of `GND` | 2.1 / 2.5 | 9.1 / 10.1 | 21.3 / 22.9 |
| Value preview | 10.6 / 13.0 | 20.9 / 25.8 | 45.3 / 57.2 |
| New block place | 21.3 / 29.9 | 31.2 / 32.5 | 42.2 / 59.0 |

**Full recomputation against the warm session**, 31 alternating pairs with equal answers, p50 in milliseconds:

| Operation | Project | Full | Warm | Full / warm |
| --- | --- | ---: | ---: | ---: |
| Lookup | 500 parts | 493 | 3.1 | 160 |
| Value preview | 500 parts | 493 | 11.6 | 42 |
| New block place | 500 parts | 554 | 23.4 | 24 |
| Lookup | 1,924 parts | 714 | 17.3 | 41 |
| Value preview | 1,924 parts | 805 | 20.4 | 39 |
| New block place | 1,924 parts | 814 | 37.3 | 22 |
| Value preview | 5,000 parts | 1,340 | 41.4 | 32 |

Most of the time of a full run is the start of KiCad, which Copperline asks for its version two times.

**Cache and memory:**

| Measurement | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: |
| Sheets taken from the session, lookup | 100% | 100% | 100% |
| Sheets taken from the session, value preview | 92.9% | 98.1% | 99.3% |
| KiCad processes in all warm requests | 0 | 0 | 0 |
| Peak resident memory of the server | 28 MiB | 45 MiB | 85 MiB |
| Peak of a cold opening, with the KiCad process | 62 MiB | 62 MiB | 62 MiB |

**The build before this change.** `inspect --net GND` of the two builds gives equal output. In 31 alternating pairs, the p50 / p95 were 463 / 632 ms before and 459 / 684 ms after the change.

| Item | Value |
| --- | --- |
| Date | 2026-12-23 |
| Machine | Intel(R) Xeon(R) Processor @ 2.80GHz, 4 cores, 16 GiB, Linux 6.18.44, a shared virtual machine |
| Compiler | cc (Ubuntu 13.3.0-6ubuntu2~24.04.2) 13.3.0 |
| Options | `Release`: `-O3 -DNDEBUG -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla` |
| KiCad | 10.0.9 from the official packages |

A shared machine is not quiet, so a p95 can change by more than half between two runs. Hosted runners give other times.

## Projects

`engine/bench/fixture.c` writes the projects. The bytes are always the same, and [the list of SHA-256 values](../fixtures/benchmark/projects.sha256) pins them. A test compares the files with this list, and the report of each run records them.

| Name | Sheets | Parts | Connected pins | Nets |
| --- | ---: | ---: | ---: | ---: |
| `panel` | 8 | 500 | 2,000 | 500 |
| `stress` | 28 | 1,924 | 7,516 | 1,900 |
| `tenfold` | 71 | 5,000 | 20,000 | 5,000 |

Each project has one sheet file that is used two times, power rails in all sheets and a part with more than one unit. The block of the preview has at most 25 parts. A test compares all 500 nets of `panel` with the netlist of KiCad.

## Run it

You need Linux, Bun, CMake, Ninja and an installed KiCad 10.

```sh
bash .github/checks/engine-bench.sh [<checkout-of-an-earlier-revision>] [--projects panel] [--enforce]
```

The run needs about 10 minutes for all projects. The results are in `evidence/benchmark`: `summary.json`, all single times in `raw.json`, and one input file for `c-cpp compare` for each project. The hosted job `engineering (performance)` runs the same command for each pull request, with the base of the pull request as the earlier revision.

## Rules

- **Samples:** 31 cold openings, 100 requests for each warm row and 31 pairs. The order in a pair alternates.
- **Same answers:** the SHA-256 of each report is compared with the report of a full run in another server.
- **Failures:** a timeout, a crash, another answer and a start of KiCad in a warm request are failures. A failed sample has no time and counts as slower than each good sample, so it can only make the p95 worse. One failure stops the job.
- **Validation:** all checks of the operations are on. The build has the options of a release.
- **Targets:** `--enforce` makes a missed target of `panel` a failure. The hosted job does not use it, because the machines differ. It fails if a warm request is not two times as fast as a full run, or if `inspect` is more than 25% and 50 ms slower than before the change.
- **Not measured:** Windows, macOS, a slow or remote disk, a cold file cache of the system, and the time of an AI model.
