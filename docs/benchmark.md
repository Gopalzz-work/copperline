# Benchmark of lookups and previews

The benchmark measures the [fast lookups and previews](native-previews.md) and compares each answer with a full recomputation. The targets are the [performance budgets](architecture.md#performance-acceptance).

**Result:** all targets are met for the pinned project of 500 parts on the machine below. The project of 1,924 parts also meets them on this machine, and the project of 5,000 parts does not meet the lookup target. No sample failed, had a timeout or gave another answer, and no warm request started KiCad.

These times are only for local feedback. They do not include a check by KiCad, and a preview is not a verification.

## Results

p50 / p95 in milliseconds, end to end. For the warm rows, this is the time from the request to the complete answer of the MCP server.

| Operation | Target p95 | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: | ---: |
| Cold opening: a new process, first answer | 1,000 | 214 / 218 | 286 / 310 | 541 / 686 |
| Warm net lookup, six names | 10 | 1.3 / 1.5 | 4.8 / 7.8 | 14.4 / 49.4 (not met) |
| Warm lookup of `GND` | 10 | 1.3 / 2.0 | 4.1 / 5.3 | 12.9 / 15.5 (not met) |
| Warm value preview | 50 | 4.5 / 4.7 | 7.4 / 8.2 | 21.2 / 26.7 |
| Warm preview of a new block place | 200 | 10.7 / 11.7 | 15.6 / 17.2 | 28.3 / 34.5 |
| Lookup after another program changed one sheet | none | 5.9 / 6.7 | 12.9 / 15.0 | 26.5 / 29.2 |
| Failures / timeouts, all samples | 0 | 0 / 0 | 0 / 0 | 0 / 0 |

`N5`, `F7` and `P2` are local labels in each sheet. In the project of 5,000 parts such a name gives 70 nets, and its answer has a p50 between 44 and 48 ms. The other three names have a p50 between 8 and 12 ms there.

**Tool time.** The same operation in one process, without the server and the transport:

| Operation | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: |
| Lookup of `N5` | 1.0 / 1.1 | 8.4 / 11.0 | 48.9 / 92.9 |
| Lookup of `GND` | 0.9 / 1.0 | 4.8 / 5.1 | 8.0 / 9.1 |
| Value preview | 4.4 / 4.8 | 11.6 / 16.8 | 20.5 / 33.9 |
| New block place | 10.5 / 11.4 | 20.4 / 22.1 | 30.3 / 38.2 |

**Full recomputation against the warm session**, 31 alternating pairs with equal answers, p50 in milliseconds:

| Operation | Project | Full | Warm | Full / warm |
| --- | --- | ---: | ---: | ---: |
| Lookup | 500 parts | 215 | 2.0 | 107 |
| Value preview | 500 parts | 228 | 6.3 | 36 |
| New block place | 500 parts | 232 | 12.3 | 19 |
| Lookup | 1,924 parts | 282 | 8.6 | 33 |
| Value preview | 1,924 parts | 356 | 11.8 | 30 |
| New block place | 1,924 parts | 354 | 18.4 | 19 |
| Value preview | 5,000 parts | 688 | 26.0 | 26 |

In the smallest project, most of the time of a full run is the start of KiCad, which Copperline asks for its version two times.

**Cache and memory:**

| Measurement | 500 parts | 1,924 parts | 5,000 parts |
| --- | ---: | ---: | ---: |
| Sheets taken from the session, lookup | 100% | 100% | 100% |
| Sheets taken from the session, value preview | 92.9% | 98.1% | 99.3% |
| KiCad processes in all warm requests | 0 | 0 | 0 |
| Peak resident memory of the server | 28 MiB | 45 MiB | 85 MiB |
| Peak of a cold opening, with the KiCad process | 60 MiB | 60 MiB | 60 MiB |

**The build before this change.** `inspect --net GND` of the two builds gives equal output. In 31 alternating pairs, the p50 / p95 were 194 / 201 ms before and 196 / 201 ms after the change. If the earlier build refuses the installed KiCad with `unsupported_version` in each pair, there is no comparison. `summary.json` then has only `baseline_refused_kicad`, and `raw.json` has the exit, the category and the reason of the refusal for each pair. `inspect` then has no time limit from an earlier build, only the limit of 10 s for each run. The candidate must still find the net, with the same output in each pair. This does not prove that the other content of the output is correct: other tests do that.

| Item | Value |
| --- | --- |
| Date | 2026-12-23 |
| Revision | `3f91ffaa`, and `acbd8be` for the build before this change. Both have KiCad 10.0.9 as a tested release |
| Machine | Intel(R) Xeon(R) Processor @ 2.30GHz, 4 cores, 16 GiB, Linux 6.18.44, a shared virtual machine |
| Compiler | cc (Ubuntu 13.3.0-6ubuntu2~24.04.2) 13.3.0 |
| Options | `Release`: `-O3 -DNDEBUG -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla` |
| KiCad | 10.0.9 from the official packages |

The host changes the times very much. An earlier run of the same day at `f3820e5` on another host (a 2.80 GHz Xeon) took about three times as long, and the command `inspect` of the build before this change was also about three times slower there. The project of 500 parts met all targets there too: 755 ms, 5.6 ms, 17.5 ms and 37.7 ms (p95). The project of 1,924 parts missed the lookup target with 21.9 ms, and the project of 5,000 parts missed the targets for the lookup (123 ms) and the cold opening (1,438 ms). Hosted runners give other times again.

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

The run needs about 10 minutes for all projects. The results are in `evidence/benchmark`: `summary.json`, all single times in `raw.json`, and one input file for `c-cpp compare` for each project. The hosted job `engineering (performance)` runs the same command for each pull request, with the base of the pull request as the earlier revision. In a manual run and after a push, the earlier revision is the last common commit with `integration/phase-2`, or with `main` if the branch comes from there. For a commit that is already in one of these branches, it is the first parent. The job stops if it finds no such revision.

## Rules

- **Samples:** 31 cold openings, 100 requests for each warm row and 31 pairs. The order in a pair alternates.
- **Same answers:** the SHA-256 of each report is compared with the report of a full run in another server.
- **Real work:** the block must have 25 parts, and each edit must give one parsed sheet.
- **Failures:** a timeout, a crash, another answer and a start of KiCad in a warm request are failures. A failed sample has no time and counts as slower than each good sample, so it can only make the p95 worse. One failure stops the job.
- **Validation:** all checks of the operations are on. The build has the options of a release.
- **Targets:** `--enforce` makes a missed target of `panel` a failure. The hosted job does not use it, because the machines differ. It fails if a warm request is not two times as fast as a full run, or if `inspect` is more than 25% and 50 ms slower than before the change. This last limit does not apply if the earlier build refuses the installed KiCad.
- **Not measured:** Windows, macOS, a slow or remote disk, a cold file cache of the system, and the time of an AI model.
