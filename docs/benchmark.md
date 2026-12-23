# Benchmark of lookups and previews

The benchmark measures the [fast lookups and previews](native-previews.md) and compares each answer with a full recomputation. The targets are the [performance budgets](architecture.md#performance-acceptance).

**Result:** all targets are met for the pinned project of 500 parts on the machine below. The two larger projects do not meet all of them. No sample failed, had a timeout or gave another answer, and no warm request started KiCad.

These times are only for local feedback. They do not include a check by KiCad, and a preview is not a verification.

## Results

p50 / p95 in milliseconds, end to end. For the warm rows, this is the time from the request to the complete answer of the MCP server.

| Operation | Target p95 | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: | ---: |
| Cold opening: a new process, first answer | 1,000 | 642 / 755 | 764 / 905 | 1,139 / 1,438 (not met) |
| Warm net lookup, six names | 10 | 3.6 / 5.6 | 15.0 / 21.9 (not met) | 31.2 / 123 (not met) |
| Warm lookup of `GND` | 10 | 4.6 / 5.9 | 12.3 / 15.7 (not met) | 28.2 / 32.5 (not met) |
| Warm value preview | 50 | 13.8 / 17.5 | 30.1 / 33.4 | 43.4 / 48.6 |
| Warm preview of a new block place | 200 | 36.7 / 37.7 | 38.5 / 46.0 | 54.0 / 79.5 |
| Lookup after another program changed one sheet | none | 12.7 / 18.9 | 23.3 / 30.9 | 50.4 / 62.6 |
| Failures / timeouts, all samples | 0 | 0 / 0 | 0 / 0 | 0 / 0 |

A name such as `N5` is a local label in each sheet. In the project of 5,000 parts it gives 70 nets, and this answer has a p50 of about 100 ms. A name with one net has a p50 between 19 and 28 ms there.

**Tool time.** The same operation in one process, without the server and the transport:

| Operation | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: |
| Lookup of `N5` | 3.7 / 4.0 | 21.4 / 27.7 | 125 / 315 |
| Lookup of `GND` | 4.3 / 4.6 | 8.6 / 10.5 | 23.2 / 24.7 |
| Value preview | 15.0 / 15.4 | 17.0 / 20.6 | 30.4 / 38.4 |
| New block place | 32.8 / 33.6 | 32.9 / 38.6 | 40.1 / 43.2 |

**Full recomputation against the warm session**, 31 alternating pairs with equal answers, p50 in milliseconds:

| Operation | Project | Full | Warm | Full / warm |
| --- | --- | ---: | ---: | ---: |
| Lookup | 500 parts | 580 | 3.7 | 156 |
| Value preview | 500 parts | 552 | 12.1 | 45 |
| New block place | 500 parts | 659 | 30.8 | 21 |
| Lookup | 1,924 parts | 704 | 15.2 | 46 |
| Value preview | 1,924 parts | 789 | 17.5 | 45 |
| New block place | 1,924 parts | 876 | 43.2 | 20 |
| Value preview | 5,000 parts | 1,266 | 42.6 | 30 |

In the smallest project, most of the time of a full run is the start of KiCad, which Copperline asks for its version two times.

**Cache and memory:**

| Measurement | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: |
| Sheets taken from the session, lookup | 100% | 100% | 100% |
| Sheets taken from the session, value preview | 92.9% | 98.1% | 99.3% |
| KiCad processes in all warm requests | 0 | 0 | 0 |
| Peak resident memory of the server | 28 MiB | 45 MiB | 85 MiB |
| Peak of a cold opening, with the KiCad process | 62 MiB | 62 MiB | 62 MiB |

**The build before this change.** `inspect --net GND` of the two builds gives equal output. In 31 alternating pairs, the p50 / p95 were 609 / 706 ms before and 575 / 767 ms after the change.

| Item | Value |
| --- | --- |
| Date | 2026-12-23 |
| Revision | The engine of `f3820e5`, and `7d31d0a` for the build before this change, each with the KiCad 10.0.9 change `5ae706e` |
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
| `stress` | 28 | 1,924 | 7,510 | 1,894 |
| `tenfold` | 71 | 5,000 | 20,000 | 5,000 |

The nets are those with two pins or more. Each project has one sheet file that is used two times, power rails in all sheets and a part with more than one unit. The block of the preview has at most 25 parts. A test counts the parts, pins and nets of the three projects, and another one compares all 500 nets of `panel` with the netlist of KiCad.

## Run it

You need Linux, Bun, CMake, Ninja and an installed KiCad 10.

```sh
bash .github/checks/engine-bench.sh [<checkout-of-an-earlier-revision>] [--projects panel] [--enforce]
```

The run needs about 10 minutes for all projects. The results are in `evidence/benchmark`: `summary.json`, all single times in `raw.json`, and one input file for `c-cpp compare` for each project. The hosted job `engineering (performance)` runs the same command for each pull request, with the base of the pull request as the earlier revision.

## Rules

- **Samples:** 31 cold openings, 100 requests for each warm row and 31 pairs. The order in a pair alternates.
- **Same answers:** the SHA-256 of each report is compared with the report of a full run in another server.
- **Real work:** the block must have 25 parts, and each edit must give one parsed sheet.
- **Failures:** a timeout, a crash, another answer and a start of KiCad in a warm request are failures. A failed sample has no time and counts as slower than each good sample, so it can only make the p95 worse. One failure stops the job.
- **Validation:** all checks of the operations are on. The build has the options of a release.
- **Targets:** `--enforce` makes a missed target of `panel` a failure. The hosted job does not use it, because the machines differ. It fails if a warm request is not two times as fast as a full run, or if `inspect` is more than 25% and 50 ms slower than before the change.
- **Not measured:** Windows, macOS, a slow or remote disk, a cold file cache of the system, and the time of an AI model.
