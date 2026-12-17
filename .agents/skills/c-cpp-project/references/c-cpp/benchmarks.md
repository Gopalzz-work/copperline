# Compare quality, memory and speed

Set acceptance limits before you change code. Do not combine speed, quality and safety into one score.

1. Keep the same task, tests, compiler, options, hardware, data and time budget. For a plugin study, use the same model and starting revision with and without the plugin. Repeat across tasks. Keep a separate test set for evaluation.
2. Require correct output and error behavior. Record failing cases, defects, sanitizer findings and test coverage. Count a timeout or crash as a failure. Do not remove it from the sample.
3. Check ownership, cleanup, input bounds and recovery. Test empty, full, over-limit and failed allocation cases. Use host ASan, UBSan and leak checks. Check threads separately with TSan. For firmware, measure stack and memory on the target before acceptance.
4. Compare maintenance work with the same change request. Record time to a correct change, affected modules, new warnings, maximum function length and complexity. Review the API and tests. Keep the simpler change if the measured benefit is negligible.
5. Profile the normal optimized program. Find the dominant work first. Prefer less work, fewer copies and better data layout. Never remove validation or change required precision for speed.

## Paired speed test

Use one workload per comparison. Use a clean release build without sanitizers. Record the tool versions, CPU, revision, input hash and number of operations. Warm both programs. Then collect 31 pairs. Alternate which program runs first. Use the same data in each pair. Keep all raw results.

Measure elapsed microseconds with a monotonic clock. Use enough work per run to exceed timer noise. Report peak resident memory in KiB, not allocated bytes. For a Linux process, GNU time reports maximum resident size with `/usr/bin/time -f %M`. Hash the full canonical result with SHA-256. Do not hash timing or diagnostic output. Check results against an independent expected value before comparison.

Save the measurements in `.c-cpp-bench.json` at the project root. The example shows **one** pair. Replace the placeholders and supply exactly 31 pairs. Numbers must be positive integers. Use lowercase hexadecimal digests.

```json
{
  "minSpeedup": 100,
  "maxKiB": 8192,
  "pairs": [
    {
      "baseline": {"us": 200000, "kib": 6144, "digest": "baseline result SHA-256"},
      "candidate": {"us": 1800, "kib": 4096, "digest": "candidate result SHA-256"}
    }
  ]
}
```

Run `c-cpp compare --project DIR --json`. This command only reads evidence. It does not time or execute the programs. It fails if paired digests differ, the candidate peak exceeds the baseline peak or cap, or either latency threshold fails. For each series, the median is observation 16 and p95 is observation 30 in ascending order. Both candidate times multiplied by minSpeedup must be at most the respective baseline times.

Set minSpeedup to 1 to test for regressions. Use 100 only for a specific 100x goal. Repeat with each named competitor and workload. Do not infer market leadership, statistical significance, memory safety or a general quality multiplier from one result.
