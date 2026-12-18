# Manual Power of Ten, CERT C and MISRA-informed review

Status: implementer review record prepared for ticket #3. Human reviewer acceptance is pending.
This is not a formal MISRA compliance assessment and grants no certification.

## Scope

Reviewed owned production C11 sources:

- `engine/src/main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c` and `text.c`.
- `engine/src/platform/list_common.c`, `platform/posix.c` and `platform/win32.c`.
- Public headers under `engine/include` and internal headers under `engine/src`.

Excluded from production claims: tests, the fuzz harness, the bundled verifier, the prototype fixture and generated build output. The Windows adapter compiles and runs in the required Windows MSVC matrix; the POSIX adapter runs in the Linux hosted jobs and local WSL checks.

## Power of Ten review

| Rule | Review result | Evidence and checks |
| --- | --- | --- |
| Simple control flow | No production `goto` or recursion. Loops are bounded by fixed budgets or by bounded input length. | `cppcoreguidelines-avoid-goto`, `misc-no-recursion` in `.clang-tidy`; `engine-static.sh`; parser replay and fuzzing. |
| Fixed upper bounds | All buffers are fixed at compile time. No variable-length arrays or unbounded scans. | `-Wvla`; `engine/src/cp_limits.h`; limit tests in `installed_limits`; parser fuzz harness caps input at 1 MiB. |
| No dynamic allocation after initialization | Production engine sources contain no `malloc`, `calloc`, `realloc` or `free`. Storage is fixed buffers and caller-owned arrays. | `cppcoreguidelines-no-malloc`; source scan; ASan+UBSan run. |
| Short functions | Functions stay within the 60-line, 60-statement and nesting-3 limits. `collect_power_defs` in `sexpr.c` exceeded the limit and was split into `collect_power_group` plus the scan. | `readability-function-size`; `engine-static.sh`; `unit_path_join` power-symbol semantics test. |
| Low nesting | Top-level helpers keep nesting at most three. Directory listing and power-definition helpers split complex steps. | `readability-function-size.NestingThreshold`; `engine-static.sh`; #2 regression tests remain in the production job. |
| Restrict scope and visibility | File-local helpers are `static`. Public interfaces are limited to headers and the declared adapter operations. | Source review; `engine/include/copperline/copperline.h`; adapter headers. |
| Check return values and parameters | Returned status, error and limit values are checked at API boundaries. Validation remains active in release builds. | `bugprone-unused-return-value`; `-Werror`; release builds in the hosted matrix; `unit_path_join` guard-byte tests. |
| Limited preprocessor use | Headers use include guards. Preprocessor macros select platform adapters and compile-time version/profile data; macros do not hide control flow. | Source review; generated `copperline_build_profile.h` contains only string/table constants. |
| Restrict pointers and references | Public functions check null pointers and bound copies with `cp_copy`, `cp_path_join` and fixed capacities. Caller buffers use guard-byte tests. | `test_text.c`; `unit_path_join`; `unit_posix_faults`/`unit_win32_faults`; timeout and capture tests. |
| Compile warnings as errors and analyze | GCC/Clang builds use `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla`; MSVC uses `/W4 /WX`. | Hosted engine matrix (Linux GCC/Clang, macOS Apple Clang, Windows MSVC; Debug and Release); `engine-static.sh` runs clang-tidy and Cppcheck. |

## CERT C and MISRA-informed manual checks

- **Bounds and integer safety:** fixed capacities include the terminating null byte; parsers reject overflow, excessive nesting and over-budget tokens; path joins refuse overflow before writing past a buffer; size and depth limits are tested at both sides of the boundary.
- **Pointers and strings:** file opens check the opened handle against the canonical project root; symbolic links and junctions are refused; path names reject absolute paths, drive syntax, backslashes and `..`; output formatting checks return values and final flush failures.
- **Input validation:** JSON keys, duplicate keys, UTF-8, S-expression structure, library tables, format identifiers and recorded profiles are validated in release builds. Invalid input maps to exit 2; environment failures map to exit 7.
- **Concurrency:** owned production sources create no threads. The TSan gate records `not_applicable` with source-scan evidence and also proves the TSan path with `--force`. The POSIX adapter uses process groups and bounded settlement; Windows uses a kill-on-close job object.
- **Resource and error handling:** subprocess launch avoids a shell, bounds argument vectors to 8 entries and stdout capture to 256 bytes, enforces timeouts and runs cleanup tests after partial failure. Temporary capture files are confined outside project and library trees.
- **Error recovery:** failures preserve project and library bytes; the qualification workspace snapshot rejects any engine write; no silent toolchain switch occurs.

## Reviewed analyzer exceptions

These `NOLINT` annotations are in OS adapters or owned policy scopes and are recorded for reviewer acceptance:

- `platform/posix.c`: `getenv`, `readdir`, `environ` and test fault counters. `getenv`/`readdir` are C library interfaces with no portable thread-safe replacement; fault counters are compile-time test hooks. The engine creates no threads.
- `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`: `bugprone-easily-swappable-parameters` on functions with adjacent fixed buffers or flags. Parameter order is fixed by the module API and covered by installed tests on both platforms.
- `platform/posix.c`/`win32.c`: platform includes and Win32/POSIX types stay behind platform adapters; core modules use ISO C11 only.

## Tools and evidence

- `.clang-tidy` applies the Safety-critical policy (`clang-analyzer-*`, `bugprone-*`, `cert-*`, `concurrency-*`, selected `cppcoreguidelines-*`, `readability-*` and `misc-no-recursion`) with warnings as errors.
- `engine-static.sh` runs clang-tidy and Cppcheck on owned production POSIX/common sources and retains per-file logs and `evidence/static/result.json`. The hosted `engineering` job runs it as `engine-static`.
- `.github/checks/engine-sanitize.sh` runs ASan and UBSan together on the installed and unit tests.
- `.github/checks/engine-tsan.sh` and `engine-tsan-test.sh` implement the separate TSan gate and its detection self-test.
- Tool output does not prove compliance. Human review of this record and of safety rules that tools cannot prove is required before merge.

## Human review record

| Revision | Reviewer | Decision | Date | Notes |
| --- | --- | --- | --- | --- |
| Pending candidate | Pending human reviewer | Pending | Pending | No human review or waiver recorded for ticket #3. |
