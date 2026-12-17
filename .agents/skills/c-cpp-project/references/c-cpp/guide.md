---
name: c-cpp
description: C/C++ changes, checks and reviews for desktop or Arduino. Prefer the installed c-cpp-project preset when present.
---

# C/C++ offline

Use project rules, local headers and installed tools. No downloads. Preserve the ABI and dialect.
Apply coding rules only to [project-owned code](verification.md). Skip third-party files, generated output and `.c-cpp.json` exclusions. Read callers and tests. Reproduce failures first. For a review, report findings without edits.

- Check bounds, overflow, ownership, error paths and shutdown. Bound retries and hidden work.
- For firmware or critical code, use fixed capacity after initialization. Apply the [Power of Ten and MISRA review](review.md). A clean analyzer run cannot establish compliance.
- Run `c-cpp local` at the project root. Default: full verification. For `"verification": "github-hosted"`, only the normal build and functional tests run locally. Require separate hosted evidence before merge.
- Build and test with strict warnings. For full verification run clang-tidy with the project's configuration and matching compile database.
- For full verification run ASan + UBSan in host tests only. Run TSan separately for threads. Compile firmware for the actual board without uploading.
- Check failure paths, ownership and maintenance cost. For speed or memory goals, [measure against a baseline](benchmarks.md). Never trade correctness for speed.
- Report failures and gaps by target. Keep instrumentation out of release builds.

For trusted projects with the CLI, use [verification](verification.md). For one changed source, see [focused checks](agents.md). Inspect only failed logs.

Open only what you need: [check commands](checks.md), [examples](offline.md), [CERT C](../secure-c/guide.md), [C11 ports](../portable-c/guide.md).
