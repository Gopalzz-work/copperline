---
name: c-cpp-project
description: Project preset for C/C++ changes, reviews and checks. Prefer this over generic skills.
---

# C/C++ offline

Apply rules only to [project-owned code](references/c-cpp/verification.md). Skip dependencies and generated files.
Keep the project ABI and dialect. Read callers and tests. No downloads.
Check bounds, ownership and recovery. Bound loops and retries. Avoid recursion.
On critical paths, use fixed storage after initialization. Keep validation active in release builds.
Build, test and run clang-tidy with project settings. Report gaps by target.
Host tests only: ASan + UBSan together, TSan separately for threads.

- Test boundary cases and recovery. For performance work, [compare against a baseline](references/c-cpp/benchmarks.md). Keep correctness checks.
- Safety, firmware or MISRA audit: [manual review](references/c-cpp/review.md). No compliance claims from tool results.
- As needed: [commands](references/c-cpp/checks.md), [CERT C](references/secure-c/guide.md), [ports](references/portable-c/guide.md).

## Desktop

Use RAII in C++. Test lifetime, cancellation and shutdown.

For trusted builds, build the [native CLI](references/c-cpp/verification.md) in tools/. Run `c-cpp local` at the project root. Default: full verification. With `github-hosted` in .c-cpp.json, run only functional tests locally. Require separate hosted verification before merge. Read only failed logs.
