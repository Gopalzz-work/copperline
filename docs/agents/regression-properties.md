# Every fixed bug becomes a CI property

**Turn every bug we've ever fixed into a CI property test.** A property is a rule that must hold across a family of inputs or environments.

1. Reproduce the defect before the fix. Keep the smallest safe example, the command and the failing observation.
2. State the invariant. Vary at least one relevant dimension: order, size, timing, platform, state or failure point.
3. Use a bounded deterministic set or record a replayable seed. Include the original failure case and a nearby valid case.
4. Show that the old behaviour fails and the correction passes. Keep an independent oracle. A crash, timeout, empty run or missing result must not pass.
5. Run the property in a required job. Add its issue or commit, invariant, test path and job to this register.
   Block review if the property is missing. If the original input is private, use a redistributable reproducer. Never publish private data.

## Copperline regression register

| Source | Invariant and variation | Required check |
| --- | --- | --- |
| Synthetic panel, documented in [the trial](https://github.com/Gopalzz-work/copperline/blob/37a5dfbdc8608fd2b11a5b2c5e18d8768c6a3943/prototype/README.md#what-ran) | No dangling wires or missing power driver. All 34 pins keep their 11 nets across three record orders and KiCad re-save. | Windows Release: [panel properties](../../.github/checks/panel-properties.mjs) |
| 37a5dfb, [first hosted failure](https://github.com/Gopalzz-work/copperline/actions/runs/50034783371) | Fresh KiCad profiles resolve both stock tables. Preserve set and unset caller settings on success and refusal. | Windows Release: [profile trials](../../.github/checks/kicad-trial-test.ps1) |
| 37a5dfb, PR #29 | Vary parent time with fixed native timing in `sample()`. Returning parent time instead of native latency must fail. Balanced orders, control stability, tail latency, peak memory and sample counts must still be checked. | Engineering performance: [benchmark properties](../../.github/checks/performance-test.mjs) |
| 9286b5a, 456884d, 3ac47a7, PR #29 | Build the verifier from scratch under each physical and symlinked temporary path. Then test tool launch, bad inputs and descendant cleanup with the stub tool. | Linux and macOS Release: [host properties](../../.github/checks/verifier-properties.sh) and [boundary cases](../../.agents/skills/c-cpp-project/tools/tests/boundaries.sh) |
| PR #29 | Refresh active tickets without dispatching them again. Invalidate the dependency timestamp, tip or hosted result. Pause on incomplete native data. | Engineering verification: [active-ticket cases](../../.agents/skills/copperline-spec/eligibility-test.mjs) |
| Phase 1 scheduling (W1) | Only verified integration evidence releases an open dependency. Vary branch, ancestry, source, review, job status and issue timestamp. | Engineering verification: [eligibility properties](../../.agents/skills/copperline-spec/eligibility-test.mjs) |
| #2 inspection selection | A part query must remain found after net selection runs. Reproduced with `--part R1` returning `found: false`; then assert part and net selection together without clearing either result. | Production job: [installed inspection](../../engine/tests/case_inspect_synthetic.cmake) |
| #2 path escape classification | A child sheet path that uses `..` or resolves outside the canonical project root must return invalid input `path_escape` and preserve input bytes. Reproduced with `../evil.kicad_sch` returning `malformed_sheet`; cover valid sibling sheet and escaping path. | Production job: [invalid inputs](../../engine/tests/case_invalid_input.cmake) |
| #2 explicit recorded recovery | A recorded build that is missing must not silently switch, but a trusted explicit `KICAD_CLI` preview must override it and report `machine_setting`. Reproduced with explicit selection still failing `library_mismatch` or `recorded_missing`. | Production job: [K1 recorded missing](../../engine/tests/case_k1_recorded_missing.cmake) |
| #2 production evidence gate | Production evidence must name the candidate revision and installed executable, contain every mandatory case once with status `run`, and no failures. Vary missing executable, zero tests, missing or skipped mandatory case, failed case, stale revision and absent manifest; all must fail the gate. | Engineering verify and production: [evidence failure proofs](../../.github/checks/production-evidence-test.cmake) |

The pinned prototype is a regression fixture, not the production engine. Port the properties to production targets as they become available.
