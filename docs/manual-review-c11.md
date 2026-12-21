# Manual Power of Ten, CERT C and MISRA-informed review

Status: implementer review record prepared for ticket #3, with a historical scope of 11 production C sources and 11 headers. Human reviewer acceptance is pending.
This is not a formal MISRA compliance assessment and grants no certification.

## Scope

This record covers the historical ticket #3 scope: 11 owned production C11 sources and 11 headers. Later ticket #6 sources are listed separately under [Current inventory and ticket #6 evidence](#current-inventory-and-ticket-6-evidence). That section records the current inventory and ticket evidence only; it is not an approval.

Reviewed owned production C11 sources at ticket #3:

- `engine/src/main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c` and `text.c`.
- `engine/src/platform/list_common.c`, `platform/posix.c` and `platform/win32.c`.
- 11 headers: `engine/include/copperline/copperline.h`, `engine/src/cp_limits.h`, `inspect.h`, `json_parse.h`, `kicad_adapter.h`, `platform/platform.h`, `report.h`, `sexpr.h`, `status.h`, `text.h` and `toolchain.h`.

Excluded from production claims: tests, the fuzz harness, the bundled verifier, the prototype fixture and generated build output. The Windows adapter compiles and runs in the required Windows MSVC matrix; the POSIX adapter runs in the Linux hosted jobs and local WSL checks. The ticket #6 additions are not part of this ticket #3 review.

## Power of Ten review

| Rule | Review result | Evidence and checks |
| --- | --- | --- |
| Simple control flow | No production `goto` or recursion. Loops are bounded by fixed budgets or by bounded input length. | `cppcoreguidelines-avoid-goto`, `misc-no-recursion` in `.clang-tidy`; `engine-static.sh`; parser replay and fuzzing. |
| Fixed upper bounds | All buffers are fixed at compile time. No variable-length arrays or unbounded scans. | `-Wvla`; `engine/src/cp_limits.h`; limit tests in `installed_limits`; parser fuzz harness caps input at 1 MiB. |
| No dynamic allocation after initialization | Production engine sources contain no `malloc`, `calloc`, `realloc` or `free`. Storage is fixed buffers and caller-owned arrays. | `cppcoreguidelines-no-malloc`; source scan; ASan+UBSan run. |
| Short functions | Functions stay within the 60-line, 60-statement and nesting-3 limits. `collect_power_defs` in `sexpr.c` exceeded the limit and was split into `collect_power_group` plus the scan. | `readability-function-size`; `engine-static.sh`; `unit_path_join` power-symbol semantics test. |
| Assertions (rule 5) | In the 11 reviewed production C files and 11 headers, literal assertion count is 0: no `assert`, `static_assert`/`_Static_assert` or `NDEBUG` conditional exists. Validation is instead unconditional runtime checking: 95 explicit error-reporting call sites (`cp_error_set` and `set_*error` helpers) plus Boolean and status-returning checks in the JSON, S-expression, adapter, report and platform modules. Every failure returns a defined status and preserves project and library bytes. The desktop exception, risk and tests are recorded below. | Source scan of `engine/src` and `engine/include`; `test_text.c`; `unit_path_join`; `installed_limits`; `installed_settings`; `installed_invalid_input`; `installed_temp_confinement`; POSIX and Win32 fault tests; `fuzz_replay`; ASan+UBSan and Release build jobs. |
| Low nesting | Top-level helpers keep nesting at most three. Directory listing and power-definition helpers split complex steps. | `readability-function-size.NestingThreshold`; `engine-static.sh`; #2 regression tests remain in the production job. |
| Restrict scope and visibility | File-local helpers are `static`. Public interfaces are limited to headers and the declared adapter operations. | Source review; `engine/include/copperline/copperline.h`; adapter headers. |
| Check return values and parameters | Returned status, error and limit values are checked at API boundaries. Validation remains active in release builds. | `bugprone-unused-return-value`; `-Werror`; release builds in the hosted matrix; `unit_path_join` guard-byte tests. |
| Limited preprocessor use | Headers use include guards. Preprocessor macros select platform adapters and compile-time version/profile data; macros do not hide control flow. | Source review; generated `copperline_build_profile.h` contains only string/table constants. |
| Indirection and callbacks (rule 9) | Core logic limits pointer dereference to one level and uses caller-owned structs and fixed arrays. Bounded OS exceptions are the `argv` vectors and `const char *const *argv` in the spawn adapter (at most 8 entries including `argv[0]`, NULL-terminated, copied into fixed storage before launch) and the read-only `extern char **environ` passed to `posix_spawn`. Fixed two-dimensional arrays such as `names[][CP_NAME_CAP]` pass with an explicit count and maximum. Production engine sources contain no function pointers, callbacks, virtual dispatch or macro-hidden dereferences. The only function-pointer hook, `cp_test_capture_hook` in `platform/win32.c` with `cp_test_set_capture_hook`, is compiled only into the Windows fault-test target under `COPPERLINE_TEST_WINDOWS` and is cleared to NULL after the redirect test. | `unit_posix_faults`; `unit_win32_faults`; `installed_subprocess_capture`; `installed_temp_confinement`; `unit_path_join`; source review. |
| Compile warnings as errors and analyze | GCC/Clang builds use `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla`; MSVC uses `/W4 /WX`. | Hosted engine matrix (Linux GCC/Clang, macOS Apple Clang, Windows MSVC; Debug and Release); `engine-static.sh` runs clang-tidy and Cppcheck. |

### Rule 5 assertion inventory and desktop exception

**Inventory and scope.** Historical ticket #3 reviewed scope: 11 production C source files (`main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c`, `text.c`, `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`) and 11 headers (`engine/src/*.h`, `engine/src/platform/platform.h`, `engine/include/copperline/copperline.h`). Counts in that scope: `assert` = 0, `static_assert`/`_Static_assert` = 0, `NDEBUG` references = 0, assertion macros per function = 0. Validation is explicit and unconditional: 95 error-reporting call sites (`cp_error_set` and `set_*error` helpers) plus Boolean and status-returning checks in the JSON parser, S-expression parser, KiCad adapter, report writer and OS adapters. Parsers reject depth, token, encoding and size overruns; public boundaries return `CpError` with category, reason, message and a nonempty recovery string; platform adapters return bounded status codes. Recovery never writes design or library files.

**Desktop exception.** Reason: Copperline is a desktop read-only inspection CLI whose failures are reported to an agent or person. An aborting `assert` gives no recovery and hides the machine-readable error; explicit checks return stable JSON errors and remain active in Release builds even though CMake Release adds `-DNDEBUG`. Risk: an internal invariant violation that external input cannot reach is not trapped by a debug assertion; it relies on tests, strict warnings, static analysis, fuzzing and sanitizers, so this is an accepted gap, not proof of absence. Tests: `test_text.c`, `unit_path_join`, `unit_posix_faults`/`unit_win32_faults`, `installed_limits`, `installed_settings`, `installed_invalid_input`, `installed_temp_confinement`, `installed_s6_*` environment cases, `fuzz_replay`, ASan+UBSan and hosted Release builds. This record does not claim compliance or certification.

## CERT C and MISRA-informed manual checks

- **Bounds and integer safety:** fixed capacities include the terminating null byte; parsers reject overflow, excessive nesting and over-budget tokens; path joins refuse overflow before writing past a buffer; size and depth limits are tested at both sides of the boundary.
- **Pointers and strings:** file opens check the opened handle against the canonical project root; symbolic links and junctions are refused; path names reject absolute paths, drive syntax, backslashes and `..`; output formatting checks return values and final flush failures.
- **Input validation:** JSON keys, duplicate keys, UTF-8, S-expression structure, library tables, format identifiers and recorded profiles are validated in release builds. Invalid input maps to exit 2; environment failures map to exit 7.
- **Concurrency:** owned production sources create no threads. The TSan gate records `not_applicable` with source-scan evidence and also proves the TSan path with `--force`. The POSIX adapter uses process groups and bounded settlement; Windows uses a kill-on-close job object.
- **Resource and error handling:** subprocess launch avoids a shell, bounds argument vectors to 8 entries and stdout capture to 256 bytes, enforces timeouts and runs cleanup tests after partial failure. Temporary capture files are confined outside project and library trees.
- **Error recovery:** failures preserve project and library bytes; the qualification workspace snapshot rejects any engine write; no silent toolchain switch occurs.

## Reviewed analyzer exceptions

These `NOLINT` annotations are in OS adapters or owned policy scopes and are recorded for reviewer acceptance in the ticket #3 scope. The ticket #6 annotations are listed under Current inventory and ticket #6 evidence:

- `platform/posix.c`: `getenv`, `readdir`, `environ` and test fault counters. `getenv`/`readdir` are C library interfaces with no portable thread-safe replacement; fault counters are compile-time test hooks. The engine creates no threads.
- `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`: `bugprone-easily-swappable-parameters` on functions with adjacent fixed buffers or flags. Parameter order is fixed by the module API and covered by installed tests on both platforms.
- `platform/posix.c`/`win32.c`: platform includes and Win32/POSIX types stay behind platform adapters; core modules use ISO C11 only.

## Tools and evidence

- `.clang-tidy` applies the Safety-critical policy (`clang-analyzer-*`, `bugprone-*`, `cert-*`, `concurrency-*`, selected `cppcoreguidelines-*`, `readability-*` and `misc-no-recursion`) with warnings as errors.
- `engine-static.sh` runs clang-tidy and Cppcheck on owned production POSIX/common sources and retains per-file logs and `evidence/static/result.json`. The hosted `engineering` job runs it as `engine-static`.
- `.github/checks/engine-sanitize.sh` runs ASan and UBSan together on the installed and unit tests.
- `.github/checks/engine-tsan.sh` and `engine-tsan-test.sh` implement the separate TSan gate and its detection self-test.
- Tool output does not prove compliance. Human review of this record and of safety rules that tools cannot prove is required before merge.

## Current inventory and ticket #6 evidence

This section records the current tree after ticket #6. It does not extend the ticket #3 review scope and does not claim approval.

| Item | Current inventory | Notes |
| --- | ---: | --- |
| Owned production C sources | 20 | 11 reviewed for ticket #3 plus 9 added by ticket #6: `engine/src/json_scan.c`, `requirements.c`, `requirements_units.c`, `requirements_eval.c`, `requirements_trace.c`, `requirements_json.c`, `requirements_operation.c`, `requirements_report.c` and `requirements_cli.c`. |
| Headers | 16 | 11 reviewed for ticket #3 plus 5 added by ticket #6: `engine/src/json_scan.h`, `requirements.h`, `requirements_internal.h`, `requirements_operation.h` and `requirements_cli.h`. |
| Owned static and coverage sources | 19 | `.github/checks/engine-static.sh` and `engine/tests/owned_sources.cmake` list 19 POSIX/common sources, including the 9 ticket #6 sources. `engine/src/platform/win32.c` is compiled and tested in the Windows MSVC job. |

Ticket #6 evidence and review status:

- The ticket #6 rule 5 note, fixed budgets, stack measurements and null-argument and closed-descriptor tests are recorded in [requirements validation](requirements.md).
- The 20 production C sources and 16 headers contain no `assert`, `static_assert`/`_Static_assert` or `NDEBUG` reference. The ticket #6 modules use fixed storage, checked returns and bounded loops, with no dynamic allocation, recursion or variable-length arrays.
- Ticket #6 analyzer annotations recorded for reviewer acceptance are `bugprone-easily-swappable-parameters` in `json_scan.c`, `requirements.c`, `requirements_eval.c`, `requirements_json.c`, `requirements_report.c`, `requirements_trace.c`, `requirements_cli.c` and `requirements_cli.h`, plus static single-threaded CLI storage in `requirements_cli.c`. Human reviewer acceptance is pending.
- Supplied local evidence includes strict C11 builds, ASan plus UBSan, clang-tidy and Cppcheck with zero findings, the 11-mode `fuzz_replay` CTest and the 11-mode `engine-fuzz-test.sh` stub property run. Exact-revision GitHub-hosted jobs, the hosted AFL++ `engine-fuzz.sh` run and human review remain pending. Tool results and local checks do not prove Power of Ten, CERT C or MISRA C compliance and grant no approval or waiver.

## Human review record

| Revision | Reviewer | Decision | Date | Notes |
| --- | --- | --- | --- | --- |
| Pending candidate | Pending human reviewer | Pending | Pending | No human review or waiver recorded for ticket #3 or the ticket #6 additions. |
