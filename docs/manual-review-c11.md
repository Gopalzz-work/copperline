# Manual Power of Ten, CERT C and MISRA-informed review

Status: historical implementer review record prepared for ticket #3. Human reviewer acceptance is pending.
This is not a formal MISRA compliance assessment and grants no certification.

## Scope

### Historical ticket #3 inventory (11 sources, 11 headers)

The reviewed owned production C11 sources in the historical ticket #3 record are:

- `engine/src/main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c` and `text.c`.
- `engine/src/platform/list_common.c`, `platform/posix.c` and `platform/win32.c`.
- `engine/src/board_*.c` for ticket #53. See [the board reader](#board-reader-ticket-53).
- Public headers under `engine/include` and internal headers under `engine/src` (11 headers at that revision).

Later sources are listed separately under [Current ticket #5 scope](#current-ticket-5-scope) and [Current inventory and ticket #6 evidence](#current-inventory-and-ticket-6-evidence). Those sections record the inventory and ticket evidence only. They are not an approval.

Excluded from production claims: tests, the fuzz harness, the bundled verifier, the prototype fixture and generated build output. The Windows adapter compiles and runs in the required Windows MSVC matrix; the POSIX adapter runs in the Linux hosted jobs and local WSL checks. The ticket #6 additions are not part of this ticket #3 review.

### Current ticket #5 scope

The ticket #5 integration adds five production C11 sources: `engine/src/json_scan.c`, `circuit_json.c`, `circuit_graph.c`, `circuit_inspect.c` and `circuit_report.c`. It adds five headers: `engine/src/json_scan.h`, `circuit.h`, `circuit_inspect.h`, `circuit_internal.h` and `circuit_report.h`. With the ticket #4 round-trip sources `roundtrip.c` and `roundtrip.h`, the tree before ticket #6 contained 17 production C sources including the Windows adapter and 17 owned headers. `engine/tests/owned_sources.cmake` and `.github/checks/engine-static.sh` then listed the 16 POSIX/common owned sources for coverage and static analysis; the Windows job compiles and tests `platform/win32.c`.

The historical counts, assertion inventory and analyzer exceptions below describe only the ticket #3 11-source inventory. They do not claim manual review of the five sources added by ticket #5. Those five sources are included in the current static-analysis and coverage gates and ticket #5 automated evidence, and their human manual review remains pending. Ticket #6 requirements sources are outside this ticket #5 scope.

## Power of Ten review

| Rule | Review result | Evidence and checks |
| --- | --- | --- |
| Simple control flow | No production `goto` or recursion. Loops are bounded by fixed budgets or by bounded input length. | `cppcoreguidelines-avoid-goto`, `misc-no-recursion` in `.clang-tidy`; `engine-static.sh`; parser replay and fuzzing. |
| Fixed upper bounds | All buffers are fixed at compile time. No variable-length arrays or unbounded scans. | `-Wvla`; `engine/src/cp_limits.h`; limit tests in `installed_limits`; parser fuzz harness caps input at 1 MiB. |
| No dynamic allocation after initialization | Production engine sources contain no `malloc`, `calloc`, `realloc` or `free`, except [one allocation for an open board](#one-allocation-for-an-open-board). Other storage is fixed buffers and caller-owned arrays. | `cppcoreguidelines-no-malloc`; source scan; ASan+UBSan run. |
| Short functions | Functions stay within the 60-line, 60-statement and nesting-3 limits. `collect_power_defs` in `sexpr.c` exceeded the limit and was split into `collect_power_group` plus the scan. | `readability-function-size`; `engine-static.sh`; `unit_path_join` power-symbol semantics test. |
| Assertions (rule 5) | In the 11 reviewed production C files and 11 headers, literal assertion count is 0: no `assert`, `static_assert`/`_Static_assert` or `NDEBUG` conditional exists. Validation is instead unconditional runtime checking: 95 explicit error-reporting call sites (`cp_error_set` and `set_*error` helpers) plus Boolean and status-returning checks in the JSON, S-expression, adapter, report and platform modules. Every failure returns a defined status and preserves project and library bytes. The desktop exception, risk and tests are recorded below. | Source scan of `engine/src` and `engine/include`; `test_text.c`; `unit_path_join`; `installed_limits`; `installed_settings`; `installed_invalid_input`; `installed_temp_confinement`; POSIX and Win32 fault tests; `fuzz_replay`; ASan+UBSan and Release build jobs. |
| Low nesting | Top-level helpers keep nesting at most three. Directory listing and power-definition helpers split complex steps. | `readability-function-size.NestingThreshold`; `engine-static.sh`; #2 regression tests remain in the production job. |
| Restrict scope and visibility | File-local helpers are `static`. Public interfaces are limited to headers and the declared adapter operations. | Source review; `engine/include/copperline/copperline.h`; adapter headers. |
| Check return values and parameters | Returned status, error and limit values are checked at API boundaries. Validation remains active in release builds. | `bugprone-unused-return-value`; `-Werror`; release builds in the hosted matrix; `unit_path_join` guard-byte tests. |
| Limited preprocessor use | Headers use include guards. Preprocessor macros select platform adapters and compile-time version/profile data; macros do not hide control flow. | Source review; generated `copperline_build_profile.h` contains only string/table constants. |
| Indirection and callbacks (rule 9) | Core logic limits pointer dereference to one level and uses caller-owned structs and fixed arrays. Bounded OS exceptions are the `argv` vectors and `const char *const *argv` in the spawn adapter (at most 8 entries including `argv[0]`, NULL-terminated, copied into fixed storage before launch) and the read-only `extern char **environ` passed to `posix_spawn`. Fixed two-dimensional arrays such as `names[][CP_NAME_CAP]` pass with an explicit count and maximum. Production engine sources contain no function pointers, callbacks, virtual dispatch or macro-hidden dereferences. The only function-pointer hook, `cp_test_capture_hook` in `platform/win32.c` with `cp_test_set_capture_hook`, is compiled only into the Windows fault-test target under `COPPERLINE_TEST_WINDOWS` and is cleared to NULL after the redirect test. | `unit_posix_faults`; `unit_win32_faults`; `installed_subprocess_capture`; `installed_temp_confinement`; `unit_path_join`; source review. |
| Compile warnings as errors and analyze | GCC/Clang builds use `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla`; MSVC uses `/W4 /WX`. | Hosted engine matrix (Linux GCC/Clang, macOS Apple Clang, Windows MSVC; Debug and Release); `engine-static.sh` runs clang-tidy and Cppcheck. |

### Rule 5 assertion inventory and desktop exception

**Inventory and scope.** Historical ticket #3 reviewed scope: 11 production C source files (`main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c`, `text.c`, `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`) and 11 headers (`engine/src/*.h`, `engine/src/platform/platform.h`, `engine/include/copperline/copperline.h`). Counts in that historical scope: `assert` = 0, `static_assert`/`_Static_assert` = 0, `NDEBUG` references = 0, assertion macros per function = 0. Validation is explicit and unconditional: 95 error-reporting call sites (`cp_error_set` and `set_*error` helpers) plus Boolean and status-returning checks in the JSON parser, S-expression parser, KiCad adapter, report writer and OS adapters. Parsers reject depth, token, encoding and size overruns; public boundaries return `CpError` with category, reason, message and a nonempty recovery string; platform adapters return bounded status codes. Recovery never writes design or library files.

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

- `platform/posix.c`: `getenv`, `setenv`, `unsetenv`, `readdir` (`concurrency-mt-unsafe`), `environ` and test fault counters. These functions are C library interfaces with no portable thread-safe replacement; fault counters are compile-time test hooks. `setenv` and `unsetenv` change the variables of this process before it starts another program. The engine creates no threads. Risk: with a second thread, one thread could read a value while another one changes it. See [all annotations](#all-analyzer-annotations-of-version-100).
- `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`: `bugprone-easily-swappable-parameters` on functions with adjacent fixed buffers or flags. Parameter order is fixed by the module API and covered by installed tests on both platforms.
- `sexpr.c`: `bugprone-easily-swappable-parameters` on `move_tail`, which has two offsets and a count. Shorter, equal and longer edits in `installed_roundtrip_line_endings` cover their order.
- `roundtrip.c`: `cppcoreguidelines-avoid-non-const-global-variables` on `rt_planned_sheet`, the copy (at most 16 MiB) of the edit sheet at planning time. It is static because it is too large for the stack. One run of the command uses it, and the engine has one thread. `installed_roundtrip_integrity` covers each comparison with it.
- `roundtrip.c`: `bugprone-easily-swappable-parameters` on `rt_check_staged` and `rt_verify_staged`, which have the staging name and the staging path. The order is the same as in the other staging functions.
- `platform/posix.c`: `<signal.h>` and one SIGPIPE handler with an empty body (MISRA C signal guidance). It makes a write to a pipe without a reader return an error. A handler is used because an ignored signal is inherited by `kicad-cli`. The handler reads and writes no data. Human reviewer acceptance is pending.
- `platform/posix.c`/`win32.c`: platform includes and Win32/POSIX types stay behind platform adapters; core modules use ISO C11 only.

### Two calls of `memset` and `memcpy`

- **Rule:** `clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling`. It asks for the functions of Annex K of ISO C11, such as `memset_s`.
- **Place:** `text.c`, `memset` in `cp_zero_bytes` and `memcpy` in `cp_copy_bytes`. Each call has a `NOLINTNEXTLINE` comment for this check only. No other file of the engine calls these functions.
- **Reason:** a run clears and copies work areas of many megabytes. In a build without optimization, the loop over the bytes needed a large part of the time of the tests: it ran 180 thousand million times in one coverage run. An optimized build makes the same call from the loop. Annex K is optional. glibc does not have it, and the library of MSVC has no `memset_s`.
- **Bounds:** each caller gives the size. The check for `NULL` stays before the call, because `memset` and `memcpy` with a null pointer are undefined, also with the size 0. A size of 0 changes nothing.
- **No overlap:** `memcpy` needs two separate areas. `cp_copy_bytes` had `restrict` before, so this requirement is not new. All 17 calls in 7 files were examined, and no call can overlap:
  - `board_request.c` (3): a local array and one row, or two different rows of `names`.
  - `native_preview.c` (2): the text of the preview, and a text of the session or a number on the stack.
  - `session.c` (7): the two models of a session, which are never the same one, or the text of a project and the edited text or the list of texts.
  - `sha256.c` (1): the block of 64 bytes in the state of the digest, and the data of the caller. No caller gives the state as its data. `add_part` copies only the bytes that have space in the block.
  - `sheet_pins.c` (1): the work area of the pins and the text of the sheet.
  - `sheet_reuse.c` (1, for 8 kinds of records): the new and the earlier project. They are in the two models of a session.
  - `tool_server.c` (2): the store of the runs, and the report of the current call or the picture of the view command.
- **Risk:** a wrong size writes after the area, as the loop did. A later caller with two areas that overlap gives an undefined result. The compiler does not report it. AddressSanitizer stops at a call of `memcpy` with an overlap that a test reaches.
- **Evidence:** `unit_path_join` tests both functions with `NULL`, 0, 1, 4,095, 4,096 and 1,048,579 bytes, and it compares the bytes before and after the area. `unit_script_policy` fails if a third place in `engine/src` or `engine/include` switches off this check. The ASan, UBSan and TSan jobs run both functions.
- **Status:** accepted. On 26 December 2026 the maintainer accepted these two calls and no others.

## Board reader (ticket #53)

Reviewed files: `board_format.c`, `board_lex.c`, `board_number.c`, `board_read.c`, `board_workspace.c`, `board_edit.c`, `board_copy.c`, `board_report.c`, `board_cli.c` and their headers.

### One allocation for an open board

- **Rule:** no dynamic memory (Power of Ten rule 3, `cppcoreguidelines-no-malloc`).
- **Exception:** `board_workspace.c` calls `malloc` one time when it opens a board and `free` one time when it releases it. No other file allocates memory. Both calls have a `NOLINTNEXTLINE` comment.
- **Reason:** boards have a size from some kilobytes to more than 80 MB. A fixed buffer for the 256 MiB limit would use that memory for each small command.
- **Bounds:** the size comes from the open file handle. It is checked against the limit before the allocation. The allocation has 128 additional bytes for one edit. An indexed open (#54) uses the same allocation for more free bytes and for the board index. Both shrink near the limit, so no allocation is larger than 256 MiB and 128 bytes. The pointer never moves, so no pointer into the board becomes invalid.
- **Failure:** the command returns exit `7` with the reason `out_of_memory`. A file that grows or shrinks during the read is refused.
- **Risk:** a system can promise memory that it does not have and stop the process later. The original board and existing files stay unchanged, but a staging directory can remain.
- **Status:** accepted. On 23 December 2026 the maintainer accepted one allocation for each board, sized from the file, at most 256 MiB.
- **Tests:** `unit_board` (size limit), `installed_board_faults` (no memory, close failure), and the ASan run with leak detection.

### Other findings

| Subject | Review result |
| --- | --- |
| Recursion and loops | The reader keeps open lists in an array of 64 frames. Each token uses at least one byte, so the file length bounds the main loop. The generated tables use binary search. |
| Integer safety | Lengths use unsigned 32-bit limbs with 64-bit carries. The digit count, exponent and value range are checked first, so a value fits in 7 limbs. `unit_board` compares 200,000 lengths with the floating-point calculation that KiCad uses. |
| Pointers and strings | Tokens are offsets into one buffer with a known length. No function needs a terminating null byte in the board. Reports replace bytes that are not printable ASCII. |
| Format tables | A format without writers has a null pointer and the count 0, because C11 has no empty array. The writer search checks the count first. |
| Lists without a name | The reader reads the first token of the content again with a saved copy of the lexer. The list counts for the depth limit. |
| Files | The copy uses the existing directory-handle functions: exclusive creation, no-replace rename and identity checks. It does not use the schematic writer in `roundtrip.c` or `sexpr.c`. |
| Access rights | On Windows, a copy keeps the access rights of its private staging directory, so only the current user can open it. The project copy has the same behaviour. A correction needs a change to the shared platform code or a direct write to the final name, which could leave a partial file. The behaviour is documented and is an open risk. |
| Edits | A workspace that a refused edit changed is never written. The complete result is read with the same rules before a write, and the file is compared with the original after it. |
| Test hooks | `COPPERLINE_TEST_BOARD_ALLOC_FAIL` and `COPPERLINE_TEST_BOARD_EDIT_TEXT` exist only with `COPPERLINE_TEST_FAULTS`. The installed program does not have them. |
| Assertions | The board files have no `assert`. The desktop exception for rule 5 applies. |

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
| Owned production C sources | 25 | 17 before ticket #6 (11 reviewed for ticket #3, `roundtrip.c` from ticket #4 and 5 from ticket #5, including the shared `json_scan.c`) plus 8 added by ticket #6: `engine/src/requirements.c`, `requirements_units.c`, `requirements_eval.c`, `requirements_trace.c`, `requirements_json.c`, `requirements_operation.c`, `requirements_report.c` and `requirements_cli.c`. |
| Headers | 21 | 17 before ticket #6, including the shared `json_scan.h`, plus 4 added by ticket #6: `engine/src/requirements.h`, `requirements_internal.h`, `requirements_operation.h` and `requirements_cli.h`. |
| Owned static and coverage sources | 24 | `.github/checks/engine-static.sh` and `engine/tests/owned_sources.cmake` list 24 POSIX/common sources, including the 8 ticket #6 sources. `engine/src/platform/win32.c` is compiled and tested in the Windows MSVC job. |

Ticket #6 evidence and review status:

- The ticket #6 rule 5 note, fixed budgets, stack measurements and null-argument and closed-descriptor tests are recorded in [requirements validation](requirements.md).
- The 25 production C sources and 21 headers contain two `_Static_assert` declarations. `requirements_operation.c` checks that the diagnostic capacity agrees with the limit message. `requirements_json.c` checks that the unit bit of each endpoint follows its value bit. They have no runtime effect. There is no runtime `assert`, no `static_assert` macro and no `NDEBUG` reference. The ticket #6 modules use fixed storage, checked returns and bounded loops, with no dynamic allocation, recursion or variable-length arrays.
- Ticket #6 analyzer annotations recorded for reviewer acceptance are `bugprone-easily-swappable-parameters` in `json_scan.c`, `requirements.c`, `requirements_eval.c`, `requirements_json.c`, `requirements_report.c`, `requirements_trace.c`, `requirements_cli.c` and `requirements_cli.h`, plus static single-threaded CLI storage in `requirements_cli.c`. Human reviewer acceptance is pending.
- Supplied local evidence includes strict C11 builds, ASan plus UBSan, clang-tidy and Cppcheck with zero findings, the 12-mode `fuzz_replay` CTest and the 12-mode `engine-fuzz-test.sh` stub property run. Exact-revision GitHub-hosted jobs, the hosted AFL++ `engine-fuzz.sh` run and human review remain pending. Tool results and local checks do not prove Power of Ten, CERT C or MISRA C compliance and grant no approval or waiver.

## Ticket #8 inventory and evidence

This section records the additions of ticket #8. It does not claim approval.

| Item | Inventory after ticket #8 | Notes |
| --- | ---: | --- |
| Owned production C sources | 36 | 25 before ticket #8 plus 11: `engine/src/json_tree.c`, `json_write.c`, `part_record.c`, `part_check.c`, `kicad_library.c`, `part_match.c`, `part_binding.c`, `part_search.c`, `part_resolve.c`, `part_report.c` and `part_cli.c`. |
| Headers | 30 | 21 before ticket #8 plus 9: `json_tree.h`, `json_write.h`, `kicad_library.h`, `part_binding.h`, `part_cli.h`, `part_match.h`, `part_record.h`, `part_report.h` and `part_resolve.h`. |
| Owned static and coverage sources | 35 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the new sources use the shared JSON scanner, S-expression tokenizer, quantity parser, FNV-1a hash, bounded file reader and toolchain discovery. `sexpr.h` now gives the tokenizer to `kicad_library.c`. No second tokenizer exists.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The alias search stops after eight steps, and the nesting of symbols and footprints uses a fixed stack of 256 levels. The search for exchanged pins compares each pad with each other pad at most a fixed number of times, for at most 1,024 pads. The open symbols are in one list of 32,768 entries, and a stable merge sort of indexes puts them in order. The outer loop doubles the run width, so it has at most 15 steps. All loops use a fixed budget or the length of a bounded input. The two CLI buffers are static and use about 62 MB, mostly for one library file of up to 32 MiB and for the list of open symbols.
- **Stack:** the budget of [requirements validation](requirements.md) applies: 16384 bytes for one function and less than 32768 bytes for one internal call path, without the static CLI buffers. The largest frame of the new sources is 11920 bytes, in `cp_part_match_symbol`. The deepest path is `cp_part_check_run`, `cp_part_search_run` (4544 bytes) and `cp_part_match_symbol`, with less than 20000 bytes in total (GCC 13.3.0, `-O3 -fstack-usage`; `-O0` gives 11664 bytes for the largest frame).
- **OS calls:** the new sources call the existing bounded reader. They contain no OS call.
- **Assertions:** the new sources use unconditional checks and no `assert`. One `_Static_assert` in `part_match.c` checks that pin and pad indexes fit in `unsigned short`. The desktop exception for rule 5 applies.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in `json_write.c`, `kicad_library.c`, `part_check.c`, `part_match.c`, `part_record.c`, `part_report.c`, `part_resolve.c` and `part_search.c`, and `cppcoreguidelines-avoid-non-const-global-variables` for the two static CLI buffers in `part_cli.c`.
- **Checker version:** `cp_part_checker_id` gives the version of the comparison rules. A person must increase it with each change that can change a result. No test can prove that a person did this.
- **Accepted risk:** FNV-1a finds accidental changes. It does not resist a person who makes a collision on purpose.
- Local evidence includes strict C11 builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, the 17-mode `fuzz_replay` and a local libFuzzer run of the first candidate. AFL++ and the hosted jobs did not run locally. Human review is pending.

## Ticket #24 inventory and evidence

This section records the additions of ticket #24. It does not claim approval.

| Item | Inventory after ticket #24 | Notes |
| --- | ---: | --- |
| Owned production C sources | 46 | 36 before ticket #24 plus 10: `engine/src/sink.c`, `requirements_input.c`, `mcp_message.c`, `mcp_path.c`, `mcp_tools.c`, `mcp_run.c`, `mcp_result.c`, `mcp_server.c`, `mcp_cli.c` and `platform/interrupt.c`. |
| Headers | 38 | 30 before ticket #24 plus 8: `sink.h`, `requirements_input.h`, `mcp_message.h`, `mcp_path.h`, `mcp_tools.h`, `mcp_result.h`, `mcp_server.h` and `mcp_cli.h`. |
| Owned static and coverage sources | 45 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** each tool calls the operation and the report writer of the command. The report writers now write to a `CpSink`, which is a stream, a buffer or a block callback. The checks of `--measure` and `--resolve` moved to `requirements_input.c`, and both interfaces use them.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The server loop ends with the input. Each pass handles one block or one call. All other loops use a fixed budget. The server object is static and has about 9 MiB. The operation objects are static. The result of a call does not use data of an earlier call.
- **Function pointers (rule 9):** `CpSink`, `CpMcpIo` and the interrupt check use function pointers with one level. They let the tests use scripted streams and a scripted clock. The interrupt function runs in the thread of the operation, not in a signal handler.
- **Signal handler (CERT SIG30-C and SIG31-C, MISRA C signal guidance):** `end_requested` in `platform/posix.c` only records the first signal in one `volatile sig_atomic_t`. It calls no function and has no process number. The wait loop reads the record each 2 ms and then stops the process group. `settle_group` sends SIGKILL to the group again until no live process is in it. The leader stays unreaped during this time, so the system cannot give its number to another group. After the reap, only signal 0 goes to the group. Then `guard_stop` restores the actions and raises the recorded signal. The signals are blocked between the start of the child and the installation of the handler, and the handler exists only while a child runs.
- **Stack:** the largest frame of the new sources is 4800 bytes, in `cp_mcp_tool_run`. The deepest path of the server has 25200 bytes with `-O2` and 27888 bytes with `-O3`. It has an interrupt check in `cp_platform_spawn_capture` (GCC 13.3.0, `-fcallgraph-info=su`, without the C library; the edge of the interrupt function was added by hand). The budget is less than 32768 bytes. Before the first correction, the deepest path had 57784 bytes. Six large buffers moved to static storage or to the operation object: the child sheets of `process_sheet`, the installations of `collect_candidates`, the path buffer of `create_capture_fd`, the operation object of `main.c`, the names of `locate_directory` and the power symbols of `cp_sheet_parse`. `cp_project_locate` now has 2160 bytes (before: 18544) and `cp_sheet_parse` 2768 bytes (before: 19280).
- **Stack that stays open:** no function on a path of the server is above the budget of 16384 bytes for one function. The round-trip command is not part of the server. At ticket #24 it had frames up to 186720 bytes in `cp_roundtrip_run` with `-O3`. For the figures after ticket #12, see [below](#ticket-12-inventory-and-evidence). The stack was not measured with MSVC or on macOS.
- **OS calls:** they are only in `platform/posix.c` and `platform/win32.c`: stream reads and writes, binary mode and pipe state.
- **Single thread:** the storage of the server and of the operations is not safe for more than one thread. Only the main loop starts an operation.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources and in `json_write.c`, and `cppcoreguidelines-avoid-non-const-global-variables` for the static server, its configuration, the operation storage, the interrupt function, and in `platform/posix.c` the path buffer and the recorded signal.
- **Accepted risks:** see [the remaining path risks](mcp-server.md#paths), [the cancellation points](mcp-server.md#cancellation) and [the Windows notes](mcp-server.md#windows).
- `platform/win32.c` was not compiled locally. The hosted Windows jobs compiled it at `513938a` and passed the MCP tests there. The exact candidate needs a new hosted run. AFL++ did not run locally. Human review is pending.

## Ticket #10 inventory and evidence

This section records the additions of ticket #10. It does not claim approval.

| Item | Inventory after ticket #10 | Notes |
| --- | ---: | --- |
| Owned production C sources | 52 | 46 before ticket #10 plus 6: `engine/src/stock_time.c`, `stock_record.c`, `stock_live.c`, `stock_check.c`, `stock_report.c` and `stock_cli.c`. |
| Headers | 42 | 38 before ticket #10 plus 4: `stock.h`, `stock_live.h`, `stock_report.h` and `stock_cli.h`. |
| Owned static and coverage sources | 51 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the new sources use the shared JSON tree, JSON writer, bounded file reader and FNV-1a hash. The member checks of `part_record.c` are private, so `stock_record.c` has its own.
- **Loops and storage:** no recursion, `goto`, dynamic allocation, function pointer or variable-length array. Each loop has a fixed budget or the length of a bounded input. The CLI storage is static and has about 2.5 MiB. The largest stack frame is 688 bytes, in `cp_stock_report_write_sink` (GCC 13.3.0, `-O2` and `-O3`).
- **Safe default:** the value 0 of the verdict, the freshness and the status is not a pass.
- **Arithmetic:** the product of the quantities is checked before the multiplication. The calendar uses 64-bit integers and a bounded range of years.
- **Search costs:** the search for a contradiction reads at most 512 parts for each of 128 items. For a part that contradicts, it can also read the 128 items. The search for a repeated reference makes at most 2048 x 2047 / 2 comparisons.
- **Accepted risk:** the exit status and `ok` do not depend on `response.origin` or on `--as-of`. A caller that reads only the exit status can take synthetic, manual or old data for current stock. The report states this in `summary`, `not_checked`, `response.origin` and `as_of_source`. The tests and the authorized manual use need this behaviour. See [the exit status](stock-check.md#outcomes-and-exit-status).
- **Time:** the only call is ISO C `time()`. The code assumes that `time_t` counts seconds after 1970-01-01, as on each supported platform.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in `stock_record.c`, `stock_check.c` and `stock_report.c`, and `cppcoreguidelines-avoid-non-const-global-variables` for the two static objects in `stock_cli.c`.
- Hosted checks and human review are pending. MSVC and macOS did not compile this code locally.

## Reference circuit additions

This section records the additions of ticket #11. It does not claim approval.

- **Inventory:** ten sources, `engine/src/reference_*.c`, and nine headers. They are in all static, coverage and evidence lists. With ticket #10 there are 62 owned production C sources and 51 headers. The static and coverage lists have 61 sources, because `platform/win32.c` stays in the Windows MSVC job.
- **Loops and storage:** no recursion, `goto`, dynamic allocation or variable-length array. Each loop has a fixed budget. The operation object is static and has about 6.4 MiB.
- **Numbers:** 18-digit decimals with `int64_t` and `uint64_t`, and products in four 32-bit limbs. There is no floating point. Each operation rounds the minimum down and the maximum up. `unit_reference` compares 20,000 random products and quotients with whole numbers.
- **Stack:** the largest new frame is 1792 bytes with `-O2` and 2592 bytes with `-O3`, in `load_main`. The deepest path has 8840 and 9608 bytes (GCC 13.3.0, `-fcallgraph-info=su`, without the C library).
- **OS calls:** none. The files are read with `cp_project_read_bounded`, which keeps each file of a design in its directory.
- **Function pointers:** none.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation object.
- **Accepted risks:** see [what the check does not cover](reference-circuits.md#not-checked). The digests are FNV-1a. They find changes, not manipulation.
- `platform/win32.c`, MSVC and macOS were not compiled locally. Human review is pending.

## Ticket #9 inventory and evidence

This section records the additions of ticket #9. It does not claim approval.

| Item | Inventory after ticket #9 | Notes |
| --- | ---: | --- |
| Owned production C sources | 68 | 62 with tickets #10 and #11 plus 6: `engine/src/part_import.c`, `part_import_input.c`, `part_import_convert.c`, `part_import_compare.c`, `part_import_report.c` and `part_import_cli.c`. |
| Headers | 54 | 51 with tickets #10 and #11 plus 3: `part_import.h`, `part_import_report.h` and `part_import_cli.h`. |
| Owned static and coverage sources | 67 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the new sources use the shared JSON scanner, JSON tree, JSON writer, quantity parser, FNV-1a hash, bounded file reader and part record loader. The loader reads each draft before the report shows it.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. All loops use a fixed budget or the length of a bounded input. The work storage of the command is static and has about 12.5 MB, mostly for two input files of up to 4 MiB.
- **Stack:** the largest frame of the new sources is 4288 bytes, in `cp_import_match_package` (GCC 13.3.0, `-O3 -fstack-usage`). The budget is 16384 bytes for one function.
- **OS calls:** the new sources call the platform functions that create, write, close and remove one file. They contain no OS call. The create function accepts only a path that does not exist.
- **Untrusted input:** each supplier text goes through one function that refuses control characters, invisible characters and characters that change the writing direction. The credential test runs on the bytes of each input, on the decoded JSON texts and on the draft.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the six new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the two static CLI buffers in `part_import_cli.c`.
- **Accepted risks:** the credential test knows only some shapes of a secret. FNV-1a finds accidental changes and does not resist a collision on purpose. The caller states the date, the outcome and the hash of the manufacturer document, and the command cannot confirm them. After a failed write, the command removes the partial file by its path and not by its identity, because the platform interface has no such function for one file. A program that replaces the file between the close and the removal can lose its file. The command does this only at a path that it created itself.
- Local evidence: strict C11 builds with GCC 13.3 and Clang 18.1.3, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, the 22-mode `fuzz_replay` and a local AFL++ run of the mode `part-import` for 120 seconds without a crash or a hang. The complete local CTest command passed without KiCad. With the installed KiCad, `installed_real_part_evidence` stopped at its limit of 30 seconds for one command in the run before these corrections.
- The live check with an account is not done. See [the steps](datasheets-md.md#live-check-with-an-account). Hosted jobs of the exact candidate and human review are pending.

## Ticket #12 inventory and evidence

This section records the additions of ticket #12. It does not claim approval.

| Item | Inventory after ticket #12 | Notes |
| --- | ---: | --- |
| Owned production C sources | 93 | 68 with tickets #9, #10 and #11 plus 25: `engine/src/uuid.c`, `sexpr_walk.c`, `sheet_read.c`, `sheet_nets.c`, `schem_cli.c`, `schem_define.c`, `schem_files.c`, `schem_generate.c`, `schem_layout.c`, `schem_model.c`, `schem_parts.c`, `schem_plan.c`, `schem_report.c`, `schem_run.c`, `schem_text.c`, `schem_verify.c`, `schem_write.c`, `circuit_values.c`, `library_convert.c`, `library_guard.c`, `schem_diff.c`, `schem_previous.c`, `schem_source.c`, `schem_values.c` and `symbol_children.c`. |
| Headers | 71 | 54 with tickets #9, #10 and #11 plus 17: `schem.h`, `schem_cli.h`, `schem_layout.h`, `schem_plan.h`, `schem_run.h`, `schem_symbol.h`, `schem_text.h`, `schem_verify.h`, `schem_write.h`, `sexpr_walk.h`, `sheet_read.h`, `uuid.h`, `library_convert.h`, `library_guard.h`, `schem_diff.h`, `schem_values.h` and `symbol_children.h`. |
| Owned static and coverage sources | 92 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the token walk of `kicad_library.c` moved to `sexpr_walk.c`, and the library reader and the sheet reader use it. The part check, the toolchain discovery, the staged publication and the JSON writer are the existing ones.
- **Separate proof:** `schem_verify.c` compares the design with the result of `sheet_read.c` and `sheet_nets.c`. They read only the staged files and use no position of the writer. They share the S-expression tokenizer, the text functions and the library reader with it. `schem_source.c` compares each embedded definition with the installed library file.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. All loops use a fixed budget or the length of a bounded input. Nets are sets in a fixed array. The operation object is static, because one process runs one command.
- **Stack:** the largest frame of the new sources is 8792 bytes, in `cp_schem_publish` with Clang 18 and `-O3`, and 8032 bytes with GCC 13.3.0. Before the reduction it had 15960 bytes with Clang. The deepest path of `generate schematic` has 28424 bytes, and the deepest path of the MCP server has 26184 bytes (GCC, `-O3 -fcallgraph-info=su`, without the C library). The budgets are less than 16384 bytes for one function and less than 32768 bytes for one path. MSVC was not measured.
- **Stack of `roundtrip` at ticket #12** (ticket #16 [corrected it](#ticket-16-inventory-and-evidence))**:** `cp_roundtrip_run` has 256 bytes with GCC (before: 178256), because its tree and plan are static. These frames are above the budget: `rt_run_copy_stage` (42320 bytes with GCC `-O3`, 33528 bytes with Clang), `rt_verify_staged_inventory` (26672 bytes with GCC `-O2`), `rt_tree_scan_dir` (20144 bytes), and `rt_stream_copy` and `rt_hash_open_file` (16512 bytes). The deepest path has 62936 bytes. They are older than ticket #12. The command runs in the main thread only, and it is not part of the server.
- **Static storage:** the operation objects of the command have about 392 MB, mostly for the generator (184 MB) and for the limits of `inspect` (62 MB). With tickets #9, #10 and #11, the complete command has about 414 MB. It is zero storage, so the system gives memory only for the pages that a run uses.
- **Texts:** `text.c` has one UTF-8 decoder and one JSON escape function, and each reader and each report writer uses them. A buffer for a text has 512 bytes, which is 127 characters of four bytes. A text that does not fit is refused, and no function cuts one. `cp_platform_arguments_ok` refuses a Windows command line with characters outside ASCII, because the C runtime changes them to the ANSI code page without an error. This function was not compiled locally.
- **Physical pin numbers:** the importer keeps each entry of `copperline_pin_numbers` in the workspace and counts it only when the record is complete. The search by `pin_number` needs its order, so the order by physical number comes after it. The sort has at most 2048 pins.
- **OS calls:** the new sources contain no OS call. `platform/` has one new function, `cp_platform_path_identity`, which gives the device and inode, or the volume and file ID, of a directory. It opens the directory for its attributes only. `library_guard.c` treats a destination without an identity as protected.
- **Exact values:** `schem_values.c` converts and compares decimal digits. It calculates with no floating-point number. Only for a JSON number with 16 digits or more, `strtod` gives the nearest `double` of the number and of its short decimal, and the code compares the bits of the two. The rule needs a binary64 `double` (`_Static_assert`) and a correctly rounded `strtod`, as in glibc, the macOS library and the Microsoft runtime.
- **Conversion of a library:** `library_convert.c` compares hashes of each part of a symbol without the elements of the format. The units use the sum of the hashes of their items, because KiCad can write them in another order. `roundtrip.c` has two static buffers of 4 MiB for it.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, on `property_value` in `sexpr.c`, `cp_text_clean` in `text.c` and `first_pin_text` in `circuit_graph.c`, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects, in `main.c` and `roundtrip.c` also for the round trip.
- **Accepted risk:** the hashes in the manifest find accidental changes. They do not resist a person who makes a collision on purpose.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, `fuzz_replay` with 21 modes, and with 25 modes after the join with tickets #9, #10 and #11, and a libFuzzer run of the three new modes. AFL++, MSVC and the hosted jobs did not run locally. Human review is pending.

## Ticket #14 inventory and evidence

This section records the additions of ticket #14. It does not claim approval.

| Item | Inventory after ticket #14 | Notes |
| --- | ---: | --- |
| Owned production C sources | 112 | 93 before ticket #14 plus 19: `engine/src/schem_arrange.c`, `schem_body.c`, `schem_layout_bank.c`, `schem_layout_check.c`, `schem_layout_detail.c`, `schem_layout_flow.c`, `schem_layout_path.c`, `schem_layout_plan.c`, `schem_layout_route.c`, `schem_layout_side.c`, `schem_layout_simple.c`, `relayout_blocks.c`, `relayout_cli.c`, `relayout_files.c`, `relayout_groups.c`, `relayout_map.c`, `relayout_place.c`, `relayout_report.c` and `relayout_run.c`. |
| Headers | 81 | 71 before ticket #14 plus 10: `schem_arrange.h`, `schem_layout_bank.h`, `schem_layout_flow.h`, `schem_layout_parts.h`, `schem_layout_path.h`, `schem_layout_route.h`, `schem_layout_side.h`, `relayout.h`, `relayout_blocks.h` and `relayout_map.h`. |
| Owned static and coverage sources | 111 | `platform/win32.c` stays in the Windows MSVC job. |

- **Separate proof:** `schem_layout_check.c` compares the finished drawing with the rules and uses no rule of the placement. For a layout change, the sheet reader of ticket #12 finds the nets of the source and of the copy again. `relayout_map.c` finds the bytes of the coordinates, and each other byte must be equal.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. All loops use a fixed budget or the length of a bounded input. The search for groups compares each block with each other block and with at most 256 headings. The search for a wire has at most 131,072 grid points with two directions, and each state leaves the list one time. A larger drawing keeps its labels.
- **Stack:** the largest frame of the new sources is less than 10 KiB (`cp_relayout_publish`, GCC 13.3.0, `-O3`). The budget is less than 16384 bytes for one function.
- **Function pointers:** `UsePin`, `UseFolder`, `CpRelayoutPut` and the `CpReadFile` of the reader are exceptions from Power of Ten rule 9. Each one has a fixed set of static functions in the same source, or the writer of the staged copy, and the caller gives it directly.
- **Static storage:** the operation objects of the command have about 537 MB (`size`, GCC 13.3.0, `-O3`). It is zero storage, so the system gives memory only for the pages that a run uses.
- **OS calls:** the new sources contain no OS call. The copy uses the functions of `platform/` for the staged publication.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects.
- **Accepted risk:** the width of a text is an estimate from its number of characters. KiCad can draw a text with wide characters over the estimated area.

## Ticket #18 inventory and evidence

This section records the additions of ticket #18. It does not claim approval.

| Item | Inventory after ticket #18 | Notes |
| --- | ---: | --- |
| Owned production C sources | 85 | 71 before ticket #18 plus 14: `engine/src/rail_math.c`, `rail_model.c`, `rail_join.c`, `rail_load.c`, `rail_inputs.c`, `rail_eval.c`, `rail_figures.c`, `rail_budget.c`, `rail_requirements.c`, `rail_signal.c`, `rail_order.c`, `rail_text.c`, `rail_report.c` and `rail_cli.c`. |
| Headers | 59 | 55 before ticket #18 plus 4: `rail.h`, `rail_eval.h`, `rail_math.h` and `rail_model.h`. |
| Owned static and coverage sources | 84 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the JSON tree, the JSON writer, the plan, circuit, requirement and record loaders, the units, the bounded file reader and the FNV-1a hash are the existing ones. `part_record.c` gives its digest of a JSON object and two text checks to the rail model.
- **Exact values:** `rail_math.c` uses 64-bit integers with checked addition and subtraction. A product has 128 bits in two words, and the division has 64 fixed steps. It rounds one time in the direction that the caller gives. There is no floating-point number (CERT INT30-C and INT32-C apply, FLP30-C does not).
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The passes over the rails stop after at most one pass for each rail, and what remains is a source cycle. The chain of start events stops after 32 rails. The operation object has about 18 MB of zero storage in `rail_cli.c`, and the MCP server has one in the union of its operations.
- **Stack:** the largest frame of the new sources is 3984 bytes, in `check_net` of `rail_signal.c`. The deepest path is `cp_rail_cli_run` with 20384 bytes, and 13312 of them are in the existing `cp_circuit_import_json` (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). The budgets are less than 16384 bytes and less than 32768 bytes.
- **OS calls:** the new sources contain no OS call. They use the bounded reader and the path functions of `platform/`.
- **Dependencies of a result:** each rule reads a fact through a function of `rail_eval.h` that records it. A rule that reads a fact directly would give a wrong partial evaluation. The tests compare a partial evaluation with a full one for each rule in both directions, for each change of the sequences and for random changes. A result is copied by its identifier, so two results with one identifier stop the check. No tool proves that a later rule obeys this.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation object.
- **Accepted risk:** a digest finds accidental changes. It does not resist a person who makes a collision on purpose, and it does not prove who wrote a review.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, the 22-mode `fuzz_replay` and a libFuzzer run of the new mode. AFL++, MSVC and the hosted jobs did not run locally. Human review is pending.

## Ticket #22 inventory and evidence

This section records the additions of ticket #22. It does not claim approval.

| Item | Inventory after ticket #22 | Notes |
| --- | ---: | --- |
| Owned production C sources | 100 | 85 before ticket #22 plus 15: `engine/src/pcb_read.c`, `pcb_model.c`, `pcb_math.c`, `pcb_load.c`, `pcb_join.c`, `pcb_trace.c`, `pcb_width.c`, `pcb_spacing.c`, `pcb_eval.c`, `pcb_nets.c`, `pcb_rules.c`, `pcb_files.c`, `pcb_text.c`, `pcb_report.c` and `pcb_cli.c`. |
| Headers | 64 | 59 before ticket #22 plus 5: `pcb.h`, `pcb_model.h`, `pcb_read.h`, `pcb_math.h` and `pcb_eval.h`. |
| Owned static and coverage sources | 99 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the rail check runs as it is, and its results are read. The sheet reader finds the nets of the schematic, and the staged publication, the bounded file reader, the JSON tree, the JSON writer and the hash are the existing ones.
- **Exact values:** `pcb_math.c` uses integers only. The power formula uses a binary logarithm with 28 binary places and a bound of 2 units for its error, and each use takes the side that makes the width larger. The search for the width has at most 64 steps. The products stay below 2^57, and the comment of the function gives the reason (CERT INT30-C, INT32-C).
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The operation object has about 99 MB of zero storage in `pcb_cli.c`. Most of it is the existing sheet reader and rail check, and a check without `--project` does not touch the sheet reader.
- **Stack:** the largest frame of the new sources is 4624 bytes, in `cp_pcb_publish`. The deepest path is `cp_pcb_cli_run` with 22864 bytes, and 13312 of them are in the existing `cp_circuit_import_json` (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library and without calls through a pointer). The budgets are less than 16384 bytes and less than 32768 bytes.
- **OS calls:** the new sources contain no OS call. They use the functions of `platform/`.
- **Text for KiCad:** one error in a rule file disables all of its rules without a message. A class name has letters, digits, `-` and `_` only. A net name in a rule cannot have a quotation mark, a backslash, a wildcard or the start of a KiCad variable (`${`, `@{`). The KiCad case does the design rule check of a board that violates each kind of rule.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation object.
- **Accepted risk:** the behaviour of the rules comes from tests with KiCad 10.0.8 and 10.0.9. A later version can change it. The registered KiCad case finds that when it runs with the new version.

## Ticket #16 inventory and evidence

This section records the additions of ticket #16. It does not claim approval.

| Item | Inventory after ticket #16 | Notes |
| --- | ---: | --- |
| Owned production C sources | 89 | 71 before ticket #16 plus 18: `engine/src/check.c`, `check_cli.c`, `check_files.c`, `check_report.c`, `check_side.c`, `check_verdict.c`, `erc_report.c`, `expectation.c`, `finding_compare.c`, `index_sort.c`, `json_pull.c`, `kicad_run.c`, `netlist_read.c`, `schem_expect.c`, `sheet_marks.c`, `snapshot.c`, `snapshot_compare.c` and `xml_read.c`. |
| Headers | 68 | 55 before ticket #16 plus 13: `check.h`, `check_cli.h`, `erc_report.h`, `expectation.h`, `index_sort.h`, `json_pull.h`, `kicad_run.h`, `netlist_read.h`, `schem_expect.h`, `sheet_marks.h`, `snapshot.h`, `snapshot_compare.h` and `xml_read.h`. |
| Owned static and coverage sources | 88 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the private copy and the re-save are those of `roundtrip`. The staging directory, the spawn adapter, the toolchain discovery, the S-expression walk, the JSON writer and the plan reader are the existing ones. `json_pull.c` reads a report of KiCad as a stream, because it can be larger than the JSON tree permits.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The XML reader has 16 levels and a budget of events. The sort in `index_sort.c` is a heap sort with a fixed number of steps. The operation objects are static, and the program has about 830 MB of zero storage. The system gives memory only for the pages that a run uses.
- **Stack:** the check calls the round trip, so the large buffers of the round trip and of the spawn adapter are now static. The deepest path of the command line has 29672 bytes (before: 46456), and the largest frame has 13312 bytes, in `circuit_json.c` (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). No frame of the engine is above 16384 bytes. MSVC was not measured.
- **Function pointers (rule 9):** the comparison function of `index_sort.c`, the readers of the settings in `erc_report.c` and the cleanup in `platform/interrupt.c` are pointers with one level.
- **Signals (CERT SIG30-C):** the handler only records the signal, as before. `cp_platform_run_cleanup` runs later, in the normal code of `guard_stop`, after the end of the process group and before the default action of the signal.
- **OS calls:** they are only in `platform/`. The spawn adapter got a limit for the memory and for the size of each output file, and a result for a signal. A child that cannot get its limits on Linux is stopped and reaped, and the call fails. macOS has no memory limit.
- **Child process:** the private configuration, the private directory for temporary files and nine environment variables go to `kicad-cli`. `cp_kicad_close` restores the variables. The process has one thread (CERT CON and ENV02-C).
- **Integer safety:** a position is an integer in nanometres. The comparison of findings uses steps of 100 nm, because the report rounds a position.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects, the known installations in `toolchain.c`, and the buffers in `platform/posix.c`.
- **Accepted risk:** the hashes find accidental changes. They do not resist a person who makes a collision on purpose, and they do not show who reviewed an expectation.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan with both, clang-tidy and Cppcheck with zero findings, the 25-mode `fuzz_replay`, a libFuzzer run of one minute for each of the four new modes, and 23 deliberate errors in the guards of the check, each found by a test.
- **Correction 1:** the settings of the rules check, the fields and statements of the files, the comparison of the bytes of two saves, and the source without a record are in [the regression properties](agents/regression-properties.md). The readers got one more run of libFuzzer of one minute for each of the modes `rules-json`, `expectation` and `sheet-marks`. There is no new source file.
- **Correction 2:** the state of a unit is that of its symbol and of the sheets above it, and a rule area that can change it stops the check. KiCad 10.0.8 showed that an area around a sheet symbol has no effect on the parts in the sheet. The loops over the sheets above a unit and over the fields of an object have the number of sheets and of fields as their limit. There is no new source file.
- `platform/win32.c` was not compiled locally. AFL++ did not run locally. Human review is pending.

## Ticket #17 inventory and evidence

This section records the additions of ticket #17. It does not claim approval.

| Item | Inventory after ticket #17 | Notes |
| --- | ---: | --- |
| Owned production C sources | 127 | 89 before ticket #17 plus 38: `sha256.c`, `project_files.c`, `preview_binding.c`, `preview_files.c`, `command_text.c`, 16 `eval*.c`, `project_tx.c`, 4 `tx_*.c`, 6 `sheet_merge*.c` and 6 `upgrade*.c`. |
| Headers | 84 | 68 before ticket #17 plus 16. |
| Owned static and coverage sources | 126 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** a preview copies the project with `roundtrip` and compares it with the readers of `check`. `eval` and `upgrade` use one preview directory (`preview_files.c`), one binding (`preview_binding.c`) and one quoting of a command (`command_text.c`). Only `project_tx.c` writes to a project.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The operation objects are static, and the program has about 1,081 MiB of zero storage. The system gives memory only for the pages that a run uses. `upgrade` uses the work storage of `check`, and `eval` has its own in the [shared command storage](#shared-command-storage).
- **Stack:** the largest frame of the new sources has 12288 bytes, in `preview_binding.c` (GCC 13.3.0, `-O3 -fstack-usage`). No frame of the engine is above 16384 bytes. MSVC was not measured.
- **OS calls:** they are only in `platform/`. `project_tx.c` moves files through pinned directory handles, and no move replaces a file. It has the lock of the transaction directory of the project (`fcntl` on POSIX, a file without sharing on Windows), so one process at a time changes a project. The system frees the lock when the process ends.
- **SHA-256:** `sha256.c` is tested with published values, also with one million bytes in parts. It finds changes. It does not show who confirmed a preview.
- **Test hooks:** `COPPERLINE_TEST_FAULTS` adds stops and failures for the transaction and the upgrade. The installed program does not have them.
- **Accepted risk:** the lock check finds a KiCad editor that has the project open at the start of a change, but it does not prevent a later start. Windows has no flush for the names in a directory. A board in a project is copied. KiCad checks only the board with the name of the project: with the new build, and with the old one if the project has its record and it is installed ([the board](upgrade.md#the-board)). The content of another board is not compared.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck, a stop at each step of an apply and of a recovery, 400 random projects with random edits, and a real upgrade from KiCad 10.0.8 to 10.0.9 with a profile for tests. The two builds write the same file formats, so no real change of a format was tested.
- `platform/win32.c` was compiled with MinGW-w64 and warnings as errors. No test ran on Windows locally. Human review is pending.

## Tickets #13, #14, #16, #17 and #18 together

The sections above count each ticket alone. This section has the numbers after the merge. It does not claim approval.

| Item | Inventory | Notes |
| --- | ---: | --- |
| Owned production C sources | 188 | 118 with tickets #13 and #14, 14 of ticket #18, 18 of ticket #16 and 38 of ticket #17 |
| Headers | 116 | 83 with tickets #13 and #14, 4 of ticket #18, 13 of ticket #16 and 16 of ticket #17 |
| Owned static and coverage sources | 187 | `platform/win32.c` stays in the Windows MSVC job. |

- **Static storage:** the operation objects of the command have about 1,351 MB (`size`, GCC 13.3.0, `-O3`), because each command has its own object. It is zero storage, so Linux and macOS give memory only for the pages that a run uses. Windows can reserve all of it when a process starts. Nobody measured this. The [shared command storage](#shared-command-storage) reduces it after this merge.
- **Stack:** the deepest path of the command line has 30,184 bytes. It is the tool `check_schematic` of the server. The largest frame has 13,312 bytes (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library).
- **MCP:** `check_rails` has the operation number 6 and `check_schematic` has 7. The server has eight tools.
- **Fuzzing:** `fuzz_replay` has 32 modes.

## Ticket #13 inventory and evidence

This section records the additions of ticket #13. It does not claim approval.

| Item | Inventory after ticket #13 | Notes |
| --- | ---: | --- |
| Owned production C sources | 118 | 112 after ticket #14 and 6 from ticket #13: `engine/src/schem_layout_overview.c`, `schem_overview.c`, `schem_overview_order.c`, `schem_overview_index.c`, `schem_overview_parts.c` and `schem_overview_plan.c`. |
| New headers of ticket #13 | 2 | `schem_overview.h` and `schem_overview_draw.h`. |
| Owned static and coverage sources | 117 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the overview uses the drawing functions, the page sizes and the layout check of the shared boundary. It writes no file and reads no file.
- **Separate proof:** the drawing cannot change the circuit without a refusal. `schem_layout_check.c` examines the contacts of the drawing, and `schem_verify.c` reads the staged files and compares their nets with the design.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The search for the order of the blocks has a budget of 40000000 steps and reports when it stops early. The other loops use the length of a bounded array.
- **Stack:** the largest frame of the new sources is 1392 bytes (GCC 13.3.0, `-O3`), in `draw_sheet`. The paths of the call graph were not measured again.
- **Integers:** positions are 64-bit integers in nanometres. The largest page is A0, so a sum of positions cannot overflow.
- **Texts:** titles, roles and notes go through the same text checks as the other texts of a sheet. A long name makes its block wider, a long role gets more lines, and a list of ends that is too long for a note is in the index of the paths. A text that is too wide for the paper is refused. No function cuts one.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters`, on functions of the new sources that take two positions or two indexes, and `cppcoreguidelines-avoid-non-const-global-variables` for the static work objects of the drawing, the index and the search, because one process runs one command.
- **Known limit:** a drawing with more than 8192 texts is refused with `limit_exceeded`. Ticket #15 raised the limit from 1024, because a pin index has many texts.
- Local evidence includes strict builds with GCC, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, the KiCad 10.0.9 case with netlist, ERC and re-save, and random designs. AFL++, MSVC and the hosted jobs did not run locally. Human review is pending.

## Ticket #15 inventory and evidence

This section records the additions of ticket #15. It does not claim approval.

| Item | Inventory after ticket #15 | Notes |
| --- | ---: | --- |
| Owned production C sources | 170 | 150 before ticket #15 plus 20: `engine/src/drawings_cli.c`, `drawings_contact.c`, `drawings_draw.c`, `drawings_facts.c`, `drawings_files.c`, `drawings_html.c`, `drawings_index.c`, `drawings_join.c`, `drawings_map.c`, `drawings_nets.c`, `drawings_overlap.c`, `drawings_page.c`, `drawings_report.c`, `drawings_run.c`, `drawings_scan.c`, `drawings_shape.c`, `drawings_tables.c`, `schem_layout_index.c`, `schem_layout_notes.c` and `schem_layout_sides.c`. |
| New headers of ticket #15 | 7 | `drawings.h`, `drawings_cli.h`, `drawings_html.h`, `drawings_map.h`, `schem_layout_index.h`, `schem_layout_notes.h` and `schem_layout_sides.h`. |
| Owned static and coverage sources | 169 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the private copy, the netlist, the rules check and the open pins are those of ticket #16. The drawings come from `kicad-cli sch export svg`. The review changes no byte of the project and does not make a drawing itself.
- **Separate proof:** the review finds the contacts from the bytes of the sheets and has no code of the layout. The real KiCad case compares the contacts with the netlist of KiCad. The overview and detail cases find no fault in a generated drawing, before and after a save by KiCad.
- **No score:** `cp_drawings_result` gives the worst of the electrical result and the drawing result. No function subtracts a finding. The exit status comes from the same result.
- **Untrusted text:** each text of a sheet, of the netlist and of the facts file goes to a page through one function that escapes `<`, `>`, `&` and both quotes. The pages have no script, and their security policy permits only styles and images of the package. A drawing is shown as an image, so its content cannot run.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The points of a sheet and the areas of its texts are sorted with `index_sort.c`. The search for a wire, a bus, a dot or a near object compares one point with each object of the sheet, so its time grows with the square of the number of objects. The limit is 16,384 objects on one sheet. A sheet with 8,000 wires and 8,000 texts took 2.9 s. The names of nets need a time that grows with the number of nets multiplied by the number of different global names: 5,000 nets and 60,000 different names took 5.3 s, and 8,000 nets and 262,144 different names took 33 s. A name that many sheets have counts one time. The totals count each finding. The list has space for a fixed number, a listed warning gives its place to an error, and the report has the number of findings that are not in the list.
- **Stack:** the largest frame of the new review sources has 4880 bytes, in `drawings_map.c`. The deepest path of the command has about 25300 bytes, in the round trip (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). MSVC was not measured.
- **Function pointers (rule 9):** `ReadItem` in `drawings_facts.c`, `WriteContent` in `drawings_files.c` and `UseComponent` in `drawings_index.c` have one level and a fixed set of static functions in the same source.
- **Static storage:** the operation object of the command has about 210 MB of zero storage. It is a member of `CpCommandStorage`, so it does not make the program larger. The work objects for the names of nets have about 18 MB. The system gives memory only for the pages that a run uses.
- **Integers:** positions are integers in nanometres. The reader refuses a coordinate above 1.25 m, so a product of two distances fits in 64 bits. The sum of two products does not, so `is_near` examines the range first.
- **OS calls:** the new sources contain no OS call. The package uses the functions of `platform/` for the staged publication.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static work objects.
- **Accepted risks:** the areas of texts are estimates of the KiCad font. The text of a table cell that a person changes to another valid pin is compared with the netlist, but the path table and the notes of an overview are not. The column `Function` is not compared. Tables and rule areas are not read. `not_checked` in the report says so.
- Local evidence includes strict builds with GCC, ASan plus UBSan, clang-tidy and Cppcheck with zero findings in the new sources, the 33-mode `fuzz_replay`, a mutation run of 582,874 sheets and 13,660 facts files with the sanitizers, 3,600 random designs that the review reads without an error, and the cases with KiCad 10. AFL++, MSVC and the hosted jobs did not run locally. The first tracing exercise of a person found the detail pages hard to read. In a second exercise with new drawings, two of three answers were correct. One answer had a wrong pin and a missing pin. The reader said that this answer was confusing. The wrong pin counts as a fault of the drawing until the human review decides it. The human review is pending.

## Ticket #21 inventory and evidence

This section records the additions of ticket #21, and the sources that it shares with ticket #20. It does not claim approval. The numbers are those of ticket #21 on ticket #16 alone. With tickets #13, #14, #18 and #20 there are 184 owned C sources, 119 headers, 183 static and coverage sources and 38 modes of `fuzz_replay`.

| Item | Inventory after ticket #21 | Notes |
| --- | ---: | --- |
| Owned production C sources | 106 | 89 after ticket #16, 3 shared with ticket #20 (`engine/src/sim_result.c`, `sim_report.c` and `sim_tool.c`) and 14: `sim_decimal.c`, `system_read.c`, `system_scenario.c`, `system_scenario_tests.c`, `system_bind.c`, `system_source.c`, `system_variables.c`, `system_series.c`, `system_measure.c`, `system_omc.c`, `system_report.c`, `system_inputs.c`, `system_operation.c` and `system_cli.c`. |
| Headers | 77 | 68 after ticket #16 and 9: `sim_result.h`, `sim_tool.h`, `sim_decimal.h`, `system_sim.h`, `system_internal.h`, `system_omc.h`, `system_report.h`, `system_operation.h` and `system_cli.h`. |
| Owned static and coverage sources | 105 | `platform/win32.c` stays in the Windows MSVC job. |

- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The operation object is static. It has one buffer of 16 MiB, which holds one file at a time.
- **Stack:** the deepest path of `simulate system` has 20280 bytes, and the largest frame of the new sources has 4592 bytes, in `cp_omc_run` (GCC, `-O3 -fcallgraph-info=su`, without the C library). MSVC was not measured.
- **Numbers:** the scenario, the values for the model and the series are integers with a fixed number of decimal places. A measured value becomes a floating-point number only for the comparison in `sim_result.c`, which accepts a difference below a part in 10^12 as a rounding error (CERT FLP).
- **External program:** a model is code that runs as the user. The filter of the language, the private directory and the limits are not a sandbox. The [document](system-simulation.md#isolation) tells this to the user. Five variables that change the build are removed, and each variable is restored (CERT ENV).
- **OS calls:** they are only in `platform/`. The new sources use the spawn adapter and the directory functions of `sim_tool.c`.
- **Paths:** each input is opened inside the directory of the scenario, and the open file is checked, so a link cannot leave it (CERT FIO). The output is a new directory next to its final name and gets that name last.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the two static objects of `system_cli.c`.
- **Accepted risk:** the reviewer of a scenario is a stated text, and the hashes do not resist a collision on purpose. A command that is stopped by a signal can leave a private directory.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan with Clang, clang-tidy and Cppcheck with zero findings, the 29-mode `fuzz_replay`, tests with OpenModelica 1.28.0-dev.beta.2, and deliberate errors in the operation and the report, each found by a test. MSVC, AFL++ and the hosted jobs did not run locally. Human review is pending.

## Ticket #20 inventory and evidence

This section records the additions of ticket #20. It does not claim approval. The table has the numbers of the ticket alone. After the merge with tickets #13, #14, #16 and #18 there are 170 owned production C sources, 112 headers, 169 static and coverage sources, and 34 modes of `fuzz_replay`. The program then has about 1,062 MB of zero storage.

| Item | Inventory after ticket #20 | Notes |
| --- | ---: | --- |
| Owned production C sources | 109 | 89 before ticket #20 plus 20: `engine/src/sim_result.c`, `sim_report.c`, `sim_tool.c`, `spice_model.c`, `spice_syntax.c`, `spice_expression.c`, `spice_element.c`, `spice_source.c`, `spice_names.c`, `spice_scope.c`, `spice_raw.c`, `spice_measure.c`, `spice_bench.c`, `spice_bench_check.c`, `spice_bind.c`, `spice_notes.c`, `spice_deck.c`, `simulate.c`, `simulate_run.c` and `simulate_cli.c`. |
| Headers | 80 | 68 before ticket #20 plus 12: `sim_result.h`, `sim_tool.h`, `spice_model.h`, `spice_syntax.h`, `spice_expression.h`, `spice_element.h`, `spice_names.h`, `spice_raw.h`, `spice_bench.h`, `spice_deck.h`, `simulate.h` and `simulate_cli.h`. |
| Owned static and coverage sources | 107 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the private copy and the netlist are those of the schematic check (`cp_check_netlist`). The requirements loader, the JSON tree, the spawn adapter and the publication of a directory are the existing ones. `platform/` is not changed.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The operation object is static, and the command uses the storage of the schematic check. The program has about 820 MB of zero storage. The system gives memory only for the pages that a run uses.
- **Stack:** the deepest path of the command line has 29656 bytes, as before, and the path of `simulate circuit` has 23624 bytes (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). No frame is above 16384 bytes. MSVC was not measured.
- **Floating point:** a measured value is a `double` until its comparison. It is then rounded to a millionth of the unit of the limit. A value that is not finite never has a result (CERT FLP03-C and FLP04-C). The numbers in the input of ngspice are integers with an exponent.
- **Child process:** ngspice gets four environment variables, which are restored later. It gets no start file of the user, and no text of a model or a bench without a filter (CERT STR02-C and ENV03-C).
- **Accepted risk:** ngspice is not isolated by the system. The time, the memory and the size of its files are limited as for `kicad-cli`. The hashes find accidental changes only.
- Local evidence includes a build with GCC and with Clang, ASan plus UBSan, clang-tidy and Cppcheck with zero findings, all tests with KiCad 10.0.9 and ngspice 42, the `fuzz_replay`, libFuzzer runs with more than 24 million inputs for the model reader, comparisons of the model reader with ngspice 42, and deliberate errors in the guards.
- The complete case with recorded answers also ran with a Windows build of MinGW in Wine. The Windows program `ngspice_con` was not tested. AFL++ did not run locally. Human review is pending.

## Ticket #23 inventory and evidence

This section records the additions of ticket #23. It does not claim approval. The table has the numbers after ticket #20 alone. After the merge with tickets #13, #14, #16 and #18 there are 182 owned production C sources, 117 headers and 180 sources in the static and coverage lists.

| Item | Inventory after ticket #23 | Notes |
| --- | ---: | --- |
| Owned production C sources | 121 | 109 before ticket #23 plus 12: `engine/src/vary_math.c`, `vary_stats.c`, `vary_samples.c`, `vary_study.c`, `vary_check.c`, `vary_run.c`, `vary_judge.c`, `vary_notes.c`, `vary_report.c`, `vary_cli.c`, `platform/stop_posix.c` and `platform/stop_win32.c`. |
| Headers | 85 | 80 before ticket #23 plus 5: `vary.h`, `vary_study.h`, `vary_run.h`, `vary_cli.h` and `platform/stop.h`. |
| Owned static and coverage sources | 119 | `platform/win32.c` and `platform/stop_win32.c` stay in the Windows MSVC job. |

- **Reuse:** the inputs, the corners, each start of ngspice and the evidence are those of the circuit simulation. `platform/` has the new files `stop.h`, `stop_posix.c` and `stop_win32.c`. Its other files are not changed.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. A study has at most 1000 samples and 16 parameters. The operation object is static. The program has about 1,079 MB of zero storage after the merge, and 17 MB of it are from this ticket.
- **Stack:** the deepest path of the command line has 30168 bytes after the merge, as before this ticket, and the path of `simulate variation` has 24616 bytes (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). MSVC was not measured.
- **Floating point:** the samples need only basic operations, `erfc`, `sqrt` and `log`, and each sample is rounded to a millionth of its unit. A replay permits a difference of two millionths, because another C library can round `erfc` and `log` in another way. The report has whole millionths only.
- **Function pointers (rule 9):** `CpVaryStop` asks if the study must stop, and `CpVaryWatch` starts and ends the use of the signals. Both have one level and are set only by `vary_cli.c`. They keep the signals out of the study, so another caller can use it. This is a recorded exception.
- **Signals:** on POSIX, the handler only sets one `volatile sig_atomic_t` (CERT SIG30-C and SIG31-C). `sigaction` keeps it after a signal, so a burst of signals does not end the program, and there is no exception to CERT SIG34-C. An ignored signal is never caught. On Windows, the console handler runs in another thread and only sets an interlocked flag. Both are installed only from the first corner to the end of the evidence. Before that, the guard of `platform/posix.c` ends KiCad with the command, and on Windows the job does.
- **Children and Ctrl+C:** on POSIX, each child has its own process group. On Windows, each child starts with `CREATE_NO_WINDOW`, so it has another console, and in a job that ends with the command. Thus a Ctrl+C in the terminal does not reach a simulator.
- **Accepted risk:** the digest of a review finds accidental changes only.
- `platform/win32.c` and Ctrl+C on Windows were not tested locally. `platform/stop_win32.c` was only compiled, with mingw-w64 GCC. In the tests on Windows, the program calls its console handler directly, because a real event goes to each process of the console. AFL++ did not run locally. Human review is pending.

## Ticket #19 inventory and evidence

This section records the additions of ticket #19. It does not claim approval.

| Item | Inventory after ticket #19 | Notes |
| --- | ---: | --- |
| Owned production C sources | 167 | 150 before ticket #19 plus 17: `engine/src/stress_model.c`, `stress_read.c`, `stress_join.c`, `stress_load.c`, `stress_math.c`, `stress_values.c`, `stress_eval.c`, `stress_ambient.c`, `stress_part.c`, `stress_network.c`, `stress_guard.c`, `stress_fault.c`, `stress_expose.c`, `stress_scope.c`, `stress_text.c`, `stress_report.c` and `stress_cli.c`. |
| Headers | 105 | 100 before ticket #19 plus 5: `stress.h`, `stress_eval.h`, `stress_fault.h`, `stress_model.h` and `stress_read.h`. |
| Owned static and coverage sources | 166 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the rail check, its scaling and its text of values, the JSON tree and writer, the record loader, the units and the hash are the existing ones. No source of the rail check changed.
- **Exact values:** `stress_math.c` uses the scaling of `rail_math.c` with 128-bit products. Each rounding makes the margin smaller. There is no floating-point number.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The search for the nets of a fault stops after 64 passes. If the state is not stable then, the result is `no_effect_model` and not a pass. The operation object has about 30 MB of zero storage in `stress_cli.c`.
- **Stack:** the largest frame of the new sources is 7136 bytes, in `check_fault`. The deepest path is `cp_stress_cli_run` with 27104 bytes, and 13312 of them are in the existing `cp_circuit_import_json` (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). The budgets are less than 16384 bytes and less than 32768 bytes.
- **OS calls:** the new sources contain no OS call.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation object.
- **Accepted risk:** the fault rules are a static model of the declared parts. A path through a part with more than two pins that the rail model does not state as a source is not followed. `not_checked` says so in each report.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, the 32-mode `fuzz_replay` and a libFuzzer run of the new mode. AFL++, MSVC and the hosted jobs did not run locally. Human review is pending.

## Shared command storage

This section records a change of the static storage after tickets #13, #14, #16, #17 and #18. It does not claim approval.

- **Reason:** Windows cannot start a program image of 2 GiB or more, and a usual Linux link fails near the same size. Each ticket added static objects. With all open tickets together, the estimate was about 1,850 MiB.
- **Change:** one process runs one command, so the large objects of `generate schematic`, `check schematic`, `check upgrade`, `generate expectation`, `upgrade`, `eval`, `check part`, `check rails`, `review` and `mcp` are members of one union, `CpCommandStorage` in `command_storage.h`. With the tickets #13 to #18, the program needs 692 MiB instead of 1,290 MiB (GCC 13.3.0, x86-64, Release). There is no dynamic allocation, no cast and no new `.c` file. The new header `command_storage.h` is the 117th header. These numbers are from before ticket #25. With it, the program needs 761 MiB and has 125 headers.
- **Why it is safe:** `main` starts one command and then the process ends. Objects that one command needs at the same time are in one struct. The object has static storage duration, so a command starts with zero bytes, as before. The MCP operations already shared one storage, and each of them prepares its own object.
- **Rule for new objects:** put an object of more than 16 MiB in `command_storage.h`. A command must not read the member of another command.
- **MISRA C:2012 Rule 19.2 (advisory, `union`):** deviation for this storage and for the earlier union of the MCP operations. No code reads a member through another one.
- **Scope (Power of Ten rule 6):** the storage has external linkage, so that each command file can name its own member. Before, each object was visible in one file only. `check_cli.c`, `eval_cli.c`, `mcp_run.c`, `native_run.c`, `part_cli.c`, `rail_cli.c`, `relayout_cli.c`, `review_cli.c`, `schem_cli.c` and `session.c` are the only files that name it.
- **Limit:** `installed_image_size` reads the size from the ELF, PE or Mach-O header of the installed program and fails at 1,280 MiB.

## Ticket #25 inventory and evidence

This section records the additions of ticket #25. It does not claim approval.

- **New sources:** 2 `decision_*.c`, 11 `review*.c` and `authority_ssh.c`. With the sources of #13 to #18, the engine has 202 owned C sources.
- **Authority:** `authority_ssh.c` is the only method that proves a person, and `review_sign.c` is the only place that selects it. No option, variable or file of a project can select another list or another program. The program checks the owner, the rights and the links of the list each time.
- **OS calls:** they are only in `platform/`: a child process that gets bytes as its input, a child process at the terminal, a text for the terminal, the system paths, and the check of the rights. No shell is used.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The history of 999 records is one static object of about 17 MB. The `review` command uses the shared command storage. The storage of the search for affected decisions and of the sheets of a review is not in it, because `eval` and `upgrade` use both at the same time.
- **Test hooks:** only a build with `COPPERLINE_TEST_FAULTS` can select another list, another program or another date. `unit_authority` tests that the product library ignores such variables.
- **Input of `ssh-keygen`:** it asks for the password before it reads standard input. `strace` showed this with OpenSSH 9.6p1 on Linux. So the bytes stay unchanged in that time: sealed memory on Linux, a pipe on other POSIX systems, and a file without sharing on Windows. The tests on Linux run the seal and the pipe.
- **Accepted risk:** an agent with administrator rights, or one that reads the password, can sign. The history does not show that somebody removed its newest records. See the limits in [review](review.md#authority).
- **Not run locally:** Windows and macOS. `platform/win32.c` was compiled with MinGW-w64. Human review is pending.

## Ticket #26 inventory and evidence

This section records the additions of ticket #26. It does not claim approval.

| Item | Inventory after ticket #26 | Notes |
| --- | ---: | --- |
| Owned production C sources | 212 | 202 with ticket #25 and 10 new: `session.c`, `sheet_reuse.c`, `toolchain_cache.c`, `relayout_select.c`, `native_lookup.c`, `native_compare.c`, `native_preview.c`, `native_run.c`, `native_report.c` and `native_cli.c`. |
| Headers | 128 | 125 with ticket #25 and 3 new: `session.h`, `toolchain_cache.h` and `native.h`. |
| Owned static and coverage sources | 211 | `platform/win32.c` stays in the Windows MSVC job. |

- **Data between requests:** only `session.c` and `toolchain_cache.c` keep data between requests. Each request compares all bytes of the project files and of the KiCad files before it uses the data. No decision uses a time stamp. A sheet that failed to parse, and an installation whose program is a script, are never kept.
- **Late results:** the session compares all files again after the result. If one differs, the report has no result.
- **Separate proof:** `native_compare.c` compares the edited project with the project before the edit. The tests compare each warm report with the report of an empty session, and all nets of the benchmark project with the netlist of KiCad.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The session keeps two project models and the bytes of the files (306 MiB), and the KiCad files (64 MiB). The session is in `command_storage.h`, beside the union of the MCP operations, because another operation can run between two calls. With the tickets #13 to #18, #25 and #26, the program needs 933 MiB. The system gives memory only for the pages that a run uses: a server with the project of 5,000 parts had 85 MiB on Linux. Windows was not measured. It can count the zero storage as committed memory at the start of a process.
- **OS calls:** the new sources contain no OS call.
- **Shared storage of `relayout`:** its object of 85 MiB is now also a member of `CpCommandStorage`.
- **Test hooks:** `COPPERLINE_TEST_FAULTS` adds one function that the session calls before the last comparison. The installed program does not have it.
- **Accepted risk:** the libraries that `kicad-cli` loads are not compared, so no operation that runs KiCad uses the session. A person can change a file after the last comparison.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static session and report objects.
- Human review is pending.

## All tickets up to #26 together

The sections of the tickets count each one alone or on an earlier base. This section has the numbers after the merge of tickets #15, #17, #19 to #23, #25 and #26. It does not claim approval.

| Item | Inventory | Notes |
| --- | ---: | --- |
| Owned production C sources | 310 | 212 with ticket #26, 20 of ticket #15, 17 of ticket #19, 20 of ticket #20, 14 of ticket #21, 15 of ticket #22 and 12 of ticket #23 |
| Headers | 169 | 128 with ticket #26, 7 of ticket #15, 5 of ticket #19, 12 of ticket #20, 7 of ticket #21, 5 of ticket #22 and 5 of ticket #23 |
| Owned static and coverage sources | 308 | `platform/win32.c` and `platform/stop_win32.c` stay in the Windows MSVC job. |

- **Static storage:** the program needs about 978 MiB (`size`, GCC 13.3.0, `-O3`). The objects of `check constraints`, `generate constraints`, `check stress`, `simulate circuit`, `simulate system`, `simulate variation` and `generate review` are members of `CpCommandStorage` too. `drawings_cli.c`, `pcb_cli.c`, `stress_cli.c`, `simulate_cli.c`, `system_cli.c` and `vary_cli.c` name it. The netlist check that `simulate circuit` and `simulate variation` need is in the same struct as their own object.
- **Stack:** the deepest path of the command line has 31,480 bytes. It is `generate schematic` with the pin index of a detail sheet. One error object of `schem_layout_sides.c` is static for this. The deepest path of the server has 30,560 bytes, in the tool `check_schematic`. The largest frame has 13,312 bytes (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). The recovery text of an error now has 1,024 bytes instead of 512.
- **Fuzzing:** `fuzz_replay` has 47 modes.
- **Verifier:** the bundled verifier reads 512 source entries. The build has more than 256.

## Ticket #27 inventory and evidence

This section records the additions of ticket #27. It does not claim approval.

| Item | Inventory after ticket #27 | Notes |
| --- | ---: | --- |
| Owned production C sources | 323 | 310 after ticket #26 and 13 new: `bom.c`, `bom_cli.c`, 8 `handoff*.c`, `output_stage.c`, `review_check.c` and `table_write.c`. |
| Headers | 174 | 169 and 5 new. |
| Owned static and coverage sources | 321 | The two sources for Windows stay in the Windows MSVC job. |

- **One manifest:** a package has no approval of its own. `handoff.c` and `handoff_check.c` read the review file again and use the result of `authority_ssh.c`. The list `handoff.json` states a claim only, and `check handoff` makes the list and the pages again and compares the bytes.
- **Results without a requirement:** `review_check.c` reads the result of a check, of the review drawings and of each simulation in an input. A text that is not a report of the right check did not pass, and a `.json` file that is not valid JSON blocks its input, so an error in this reader blocks and never approves. A text that reaches a limit of the JSON reader (nesting or number of tokens) counts as a file of another program.
- **Copies:** `output_stage.c` compares the digest of each copied file with the digest of the review before the directory gets its name. If the program stops before that, there is no package at the destination. It never replaces a directory.
- **Untrusted text:** `table_write.c` writes a mark in front of a cell that a spreadsheet program can read as a formula. The HTML page writes all text of a project as text. The names of files in `handoff.json` go through the same check of paths as the names in a review.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The large objects are in `CpCommandStorage`. The list of the names in a directory is static in `handoff_check.c`, and the text of a JSON file (16 MiB) in `review.c`. The program needs about 995 MiB.
- **OS calls:** the new sources contain no OS call.
- **Test hooks:** `COPPERLINE_TEST_FAULTS` adds one variable that stops the copy after a number of files. The installed program does not have it.
- **Fuzzing:** the mode `handoff-json` reads the list. `fuzz_replay` has 48 modes.
- **Accepted risk:** a person can change a file of the package after the check. Do the check again before you use the package. `check handoff` proves that the files are those of the review. It does not prove that the design is good.
- **Analyzer annotations for reviewer acceptance:** 31 of `bugprone-easily-swappable-parameters` and 5 of `cppcoreguidelines-avoid-non-const-global-variables` for static objects.
- **Not run locally:** Windows and macOS. The maintainer signed the package of version 1.0.0: see [the record](release-review.md#record). The human review of the code is pending. See [review of the first release](release-review.md).

## Ticket #158 inventory and evidence

This section records the additions of ticket #158. It does not claim approval.

- **New sources:** `check_rules.c` (the rules check of a side, from `check_side.c`), `sheet_pins.c` and `net_names.c`, with the headers `sheet_pins.h` and `net_names.h`.
- **Private copy:** `check_rules.c` gives an old sheet another name, writes the sheet with all pins, runs KiCad, and puts the old sheet back, also after a failure or a timeout of KiCad. The other steps read the files as the user gave them. An error stops the check with `copy_failed`.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. Each loop over a file has the token limit of the reader. `net_names.c` sorts the names and the findings of KiCad and finds them with a binary search. It does not read a finding again that it added, so the time is that of the sorts and of the result. The output of `sheet_pins.c` ends at the first pin that does not fit. The two work areas are members of `CpCheck`, so each command that has a `CpCheck` needs more static storage.
- **OS calls:** the new sources contain no OS call.
- **Fuzzing:** the modes `sheet-marks` and `drawings-sheet` also read the pins and the names. The number of modes is the same.
- **Accepted risk:** a net that the reader of the drawings follows in another way than KiCad keeps the finding of KiCad, and its second name can change. A hidden pin whose alternate function is a power input is not in the count of the names. Ticket #162 corrects the [other findings](schematic-check.md#the-inputs-of-a-rule) that KiCad takes at random.
- Human review is pending.

## Ticket #162 inventory and evidence

This section records the additions of ticket #162. It does not claim approval.

- **New sources:** `net_members.c` (all objects of a net for a finding), `net_sheet.c` (the objects of one sheet file by their places), `net_graph.c` (the nets of all sheets), `net_state.c` (the hash of the connections of a net), `net_bus.c` (the members of a bus by name), `label_pairs.c` (labels without UUIDs that KiCad takes at random), `rule_inputs.c` (the table of the inputs of each rule), `object_inputs.c` (the texts of an object), `symbol_inputs.c` (a symbol definition without the order of its parts), `project_inputs.c` (text variables, net classes and libraries), `finding_state.c` (the hash of the inputs of each finding) and `symbol_pins.c` (the pins of a symbol definition with each text of a number), with their headers.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. Each loop over a file has the token limit of the reader. The places and the names are sorted with `index_sort.c` and found with a binary search, and the nets of all sheets are joined with a union-find list. So the time grows with n log n. The wires that go through a place are found with a binary search in sorted rows. Only many long wires on top of each other need more time. A net with 10,000 objects is a unit test. A group has at most 8 objects in the list, and one sum of hashes for all.
- **Bounds:** a net of all sheets can use 524,288 nets of single sheets and 524,288 names of ports and global nets. A finding can have more than one net, and all findings have at most 262,144 nets. With more, each finding of a net needs a review. A finding has at most two objects with texts. A project has at most 4,096 text variables and 1,024 rows in its library tables, and a group in a symbol definition has at most 32 levels. Over a limit, the finding has the reason `limit`. Only the limit of the library tables is different: with more than 1,024 rows, a finding that depends on a library has the reason [`other_library`](schematic-check.md#inputs-that-are-not-sure). The work areas are members of `CpCheck`.
- **Stack and static storage:** the largest frame of the new sources is 2,592 bytes, in `cp_symbol_inputs_read` (GCC 13.3.0, `-O3 -fstack-usage`). The installed program needs 1,120 MiB (before: 1,040 MiB), and the limit of `installed_image_size` stays 1,280 MiB. With the board commands it needs 1,143 MiB.
- **Hash:** parts without an order are a sum of hashes. `cp_hash_add` mixes each hash first, because two small changes of a plain FNV-1a hash can cancel each other, for example `V` to `W` in one text and `W` to `V` in another one. The sums find accidental changes only. An equal sum of two different nets is possible, but not by accident in practice. The hash is not a protection against a person who wants to hide a change.
- **OS calls:** the new sources contain no OS call.
- **Fuzzing:** the mode `drawings-sheet` also makes the lists and the inputs of all rules, and reads the text as a project file and a library table. The number of modes is the same.
- **Accepted risk:** the table of the inputs is for KiCad 10.0.9. A later version can read one more input for a rule in the table, so examine `erc.cpp` and `connection_graph.cpp` before you support it. The fingerprint of the libraries of KiCad has their table and one library, so another change of an installed library is not an input. Copperline can join two nets that KiCad does not connect. More changes then need a review. If Copperline divides a net that KiCad connects, a change of the other part does not change the finding. To prevent this, the nets for the connections join all that touches, all that has one name, and all that the netlist of KiCad connects, and a net with a name that only KiCad can resolve is never the same one. KiCad can also [give no finding](schematic-check.md#faults-that-kicad-does-not-report) for a new fault.
- Human review is pending.

## Ticket #167 inventory and evidence

- **Loops:** each repetition in `win32.c` uses one wait of a counter: 20 for opens, 40 for removals, 60 for renames, with 50 ms for each wait. `cp_platform_operation_begin` sets the counters to zero for the next MCP call. Another command starts with zero.
- **Identity:** each open is of the object itself and does not follow a link. In a tree, the caller of `win_open_to_remove` compares the identity of the handle with that of the list or of the owned root. For a single object, `win_open_same` reads the identity before the first try with a handle that needs no sharing, and it compares each later handle. The removal, the move and the rename then use this handle and not the name. All waits have such a comparison, also those of `win_open_owned_at`. `cp_platform_dir_open` and `cp_platform_dir_open_at` only open a directory.
- **POSIX rules of Windows:** `cp_platform_unlink` and `cp_platform_rmdir` first use `FileDispositionInfoEx`, as `DeleteFileA` does, so the name is free at once. On a drive or a Windows without it, they use the older method. The other removals use only the older method and wait for the name.
- **One try only:** `dispose_new_handle` and the capture files, because this process has the handle since the file was made. `cp_platform_lock_at`, because a lock in use is its answer. `cp_platform_remove_link`, because no command calls it. The binding of a preview and the output of an expectation do not report a partial file that stays.
- **POSIX:** `unlinkat` and `renameat` do not depend on open files, so `posix.c` has only an empty `cp_platform_operation_begin`. An open file in a directory on NFS keeps a name there, and the cleanup then fails with the name of the directory. This was not tested.
- **Accepted risks:** a file that stays open for more than two seconds keeps the private directory, and the error names it. A private file that another program moves out during the cleanup stays at its new place without a report: a removed file that another program had open looks the same, and a virus scanner can move a file to its quarantine. A FAT drive can give a new file the identity of the first one.
- **Board commands:** the copy of a board, the router, the proof, the preview of board edits, the requests and the pictures use the same functions, and no other call of Windows removes or moves a file. The copy of a board has three messages of `cleanup_failed` for a directory handle that does not close, and the router has one. They name a directory only if an earlier error named it, because it then stays. If Copperline removed the directory, they name none. The same applies to each error that replaces an earlier one (`cp_error_replace` and `cp_error_keep_directories`). A partial picture or request that cannot be removed stays: the error of a picture says so, and that of a request does not.
- Human review is pending.

## The search for KiCad in a long PATH

This section records a correction for version 1.0.0 (ticket #140). It does not claim approval.

- **Bounds:** `CP_PATH_LIST_CAP` is 32,767 bytes with the null byte, and `CP_MAX_PATH_ENTRIES` is 1,024. One loop reads the text one time. Each entry that is not empty gives one request for the kind of a file, and at most 16 files are kept. Above a limit, the search stops and reports it.
- **Selection:** `find_candidates` ignores a limit of the search only if `KICAD_CLI` is set and the caller does not compare installations. `select_explicit` then uses only the installation of `KICAD_CLI`, or gives an error. `cp_toolchain_list` and a pinned installation of an upgrade need the complete search.
- **Users of the list:** `cp_guard_in_libraries` needs each installation. It gives the safe answer if the search reached a limit, could not read a standard directory or did not run, so a caller that forgets this case refuses too. Its callers ask `cp_toolchain_is_complete` first, for the correct error. The reports show the list, and all other users read only the selected installation. An independent review found that the guard first used an incomplete list: a copy could go into the libraries of an installation that the search did not find.
- **Protected directories:** `KICAD_SHARE` replaces `library_root` of each candidate, so the guard also examines the directories beside each program and beside its link (`beside_program`). The name of the directory of the program does not matter, and a program without libraries protects nothing. An earlier revision refused a program outside a directory `bin`. That stopped KiCad from Scoop, and an independent review found it. The guard also examines `3dmodels`. Each separator of the platform divides the path of a program, and `/.` at the end is no name (`cut_name`).
- **Data directory of a user:** a directory beside a program is an installation only if it has `template`, `symbols`, `footprints` or `3dmodels`, or if a check of these names has no answer (`is_installed`). An earlier revision protected `~/.local/share/kicad` beside `~/.local/bin`, which has the default project directory of KiCad on Linux, and an independent review found it. The sources of KiCad 7.0.11, 8.0.9, 9.0.7 and 10.0.9 install `template/kicad.kicad_pro` with the program on each system. The packages `kicad` of Debian 12 and 13 and of the KiCad archive for Ubuntu have it without the library packages. On Windows and macOS, KiCad keeps the data of a user in `Documents/KiCad`, in `%APPDATA%/kicad` and below `~/Library`. None of these is a protected place beside a program, and each has the version one level lower.
- **Tables of the installations:** the path protects the complete share directory. A table only adds the libraries that are behind a link, so a table that cannot be read or parsed adds nothing. An earlier revision refused each destination then. The official tables of KiCad 7, 8 and 9 have another format, so one of these versions beside KiCad 10 stopped each command of the guard. The table step stays for each installation, also for one that is not selected, because its linked libraries were protected before, and `upgrade` has no selected installation.
- **Limit of the links:** the search keeps one candidate for each real program, with the first link. The libraries beside a second link are not protected. This is not new. To correct it, the search must keep more paths for each candidate.
- **Variables on Windows:** `GetEnvironmentVariableA` gives 0 for an absent variable and for a value of 32,767 or more characters. `cp_platform_env_get` now uses the error code, and each error other than an absent variable is `CP_ENV_OVER_LIMIT`. All other reads of variables in `engine/src` use this function, except `GetTempPathA`. `getenv` on POSIX does not have this fault.
- **Accepted risk:** the commands that use `output_stage.c` or write one file do not ask the guard, so a person can name a directory in the installed libraries with `--output`. The search ignores a relative entry of `PATH` and a directory that cannot be opened.
- **Stack and static storage:** the text of `PATH` and the names of the standard directory are in `CpDiscoveryWork`, a member of `CpToolchain`, which is always static in the program. The longest call path through the search in `win32.c`, from `main` through the MCP server, needed 46,344 bytes before this. It now needs 21,848 bytes, and 29,704 bytes with the version calls after the search. The path through the guard needs 30,624 bytes (before: 36,656), because its buffers are static. On Linux, the path through the version calls needs 20,752 bytes (before: 24,616) and the one through the guard 26,312 bytes (before: 30,832). Windows: GCC 16.2.0 of MSYS2 with `-O2`. Linux: GCC 13.3.0 with `-O3`. Both use `-fcallgraph-info=su`, without the C library and without calls through pointers. MSVC was not measured.
- **Paths above the budget of 32,768 bytes that stay open:** they are older than this correction, and it makes none of them longer. The program did not overflow its stack in a test: a main thread has 1 MiB on Windows and usually 8 MiB on Linux. A later ticket must make them shorter.

  | System | Path from `main` | Bytes | Before |
  | --- | --- | --- | --- |
  | Linux | `generate schematic`, the layout of the sheets | 33,720 | 33,720 |
  | Windows | MCP server, `check_schematic` | 42,784 | 46,344 |
  | Windows | `upgrade` | 41,216 | 44,776 |

  | Windows | `generate bom` | 39,408 | 43,368 |
  | Windows | `generate review` | 37,712 | 41,672 |
  | Windows | `check schematic` | 37,296 | 41,608 |
  | Windows | `eval` | 36,992 | 40,568 |
  | Windows | the signature of a review, with the call through a pointer added by hand | 40,032 | 40,032 |
  | Windows | `simulate variation` | 36,576 | 40,536 |
  | Windows | `simulate circuit` | 36,096 | 40,056 |
  | Windows | `generate schematic`, the layout of the sheets | 33,712 | 41,288 |

  The table has the longest path of each command. On Windows, most of them end in the cleanup of a private copy. `cp_platform_remove_owned_at` has a frame of 23,776 bytes there, which is also above the budget of 16,384 bytes for one function.
- **Accepted risk:** a request to a server that does not answer can need more than 20 seconds, and Copperline cannot stop it. This is not new. More entries can now name more such servers.
- **Analyzer annotations:** no new one in `engine/src`. The numbers of the next section are the same.
- Human review is pending.

### The search for KiCad in Phase 2

The join of version 1.0.0 into Phase 2 examined each use of the search in the board sources.

- **New callers of the guard:** `cp_board_save_start` (`eval` of a board and the tool `edit_board`) now asks `cp_toolchain_is_complete` before the guard. `prepare` in `board_proof_run.c` (`check board`, the tool `prove_board` and the board steps of `upgrade`) asks both after it selected KiCad and before it copies a file of the project. The private directory, its empty directories and the files for the output of the version calls of KiCad are there before that, as for the other checks. The system removes each of these files at the end of its call, and the command removes the directory. Before this, `check board` wrote its private copies into the libraries of another KiCad if `TMPDIR` named them.
- **Users of the list:** the other board sources read only the selected installation. `upgrade_newer.c`, `upgrade_tools.c` and `upgrade_report.c` compare the installations. They get the list from `cp_toolchain_list`, which needs the complete search.
- **Texts of errors:** `board_batch_cli.c` and `board_proof_answer.c` select a row by the text of a limit error. They have the text of version 1.0.0 now. Tests compare the check that the report names, because a compiler cannot find such a difference.
- **Accepted risk:** `inspect view --output`, `export placement --output` and `roundtrip` of a board with `--copy` do not ask the guard. They need no KiCad and make only new files.
- **Stack:** on Linux, no path is above 32,768 bytes. The deepest one has 31,480 bytes and the largest frame 13,312 bytes (`stack-use.sh`, GCC 13.3.0, `-O3`). Phase 2 made the path of the layout of the sheets shorter before this join. Windows was not measured again.

### Each place that makes a private directory and starts KiCad or a simulator

The review of this join found that `generate review` with a missing sheet asked no guard. Each place was examined after that. `cp_guard_private`, `cp_guard_temporary` and `cp_guard_in_known_libraries` are new functions of `library_guard.c`. The two first ones have the same check and the same text for all callers.

| Place | What it makes, and what it starts | The guard now | Before |
| --- | --- | --- | --- |
| `cp_kicad_open` through `cp_check_open_kicad`: `check schematic`, `check upgrade`, `generate expectation`, `generate bom`, `eval`, `simulate circuit`, `simulate variation`, the comparison of `upgrade` | `copperline-check-*`, KiCad | `cp_guard_temporary` in `prepare_destination` (`roundtrip.c`), through `cp_side_copy` | The same place asked, but the text did not name `TMPDIR` |
| `cp_kicad_open` in `drawings_run.c`: `generate review` with all sheets | The same | The same | The same |
| `select_tool` in `drawings_run.c`: `generate review` without a sheet file | The same | `cp_guard_private` | **No guard** |
| `cp_kicad_open` in `board_proof_run.c`: `check board`, `prove_board`, the board steps of `upgrade` | The same | `cp_guard_private` | A function of this file with the same check |
| `roundtrip.c`: `roundtrip` of a project, and the copies of `eval` and `upgrade` | The staging directory beside the copy, KiCad for a conversion, which uses `TMPDIR` | The destination: `cp_guard_in_libraries`. `TMPDIR`: `cp_guard_temporary` | `TMPDIR`: **no guard** |
| `schem_files.c`: `generate schematic` | The staging directory beside the output, KiCad for the drawings, which uses `TMPDIR` | The destination: `cp_guard_in_libraries`. `TMPDIR`: `cp_guard_temporary` | `TMPDIR`: **no guard** |
| The preview of `eval` (`eval.c`, `board_batch_save.c`) and of `upgrade` (`upgrade.c`), and the new project of `upgrade --adopt` | The directory of the preview or the project, KiCad for the check of a project | `cp_guard_in_libraries` after `cp_toolchain_is_complete` | The same |
| `cp_sim_stage_output`: `simulate circuit` and `simulate variation` | `copperline-simulation-*` beside the output, ngspice | `cp_guard_in_known_libraries` | **No guard** |
| `cp_sim_stage_output`: `simulate system` | The same directory for the evidence. OpenModelica does not work in it | `cp_guard_in_known_libraries` | **No guard** |
| `cp_sim_stage_private` in `system_omc.c`: `simulate system` | `copperline-simulation-*` in `TMPDIR`, `omc` and the model | `cp_sim_temporary_ok` | **No guard** |
| `cp_sim_stage_private` in `vary_run.c`: each run of `simulate variation` | The same directory, ngspice | `cp_simulate_open` asked for the same `TMPDIR` before: `cp_sim_temporary_ok`, then `cp_guard_temporary` | `cp_simulate_open` asked for it through the copy of the project |
| `cp_simulate_solver`: the version call of ngspice | A file for the output, ngspice | `cp_sim_temporary_ok` | **No guard.** Only the project was refused |
| `run_probe` in `toolchain.c`: the version calls of KiCad, for each command that selects KiCad | A file for the output, KiCad | `path_in_forbidden` of the platform: the project and the libraries of the called KiCad only | The same |

- **The version calls:** a guard is not possible there, because the search that it needs is a part of the same step, and a command that only reads must work. The file has no name on POSIX before KiCad starts, and Windows removes it when its handle closes. KiCad itself leaves its empty directory `org.kicad.kicad/instances` in `TMPDIR` at each version call (KiCad 10.0.9 on Linux). For `roundtrip`, `generate schematic` and the commands that only read, this is the `TMPDIR` of the user, also if the command then refuses it. The other commands set `TMPDIR` to their private directory first.
- **Not in the table:** `authority_ssh.c` starts `ssh-keygen`, and `freerouting_run.c` starts Java for the router. They start neither KiCad nor a simulator. The router has no command in this version. The other commands with `--output` start no program after they make the directory.
- **A simulation without KiCad:** `simulate system` does not use KiCad, so `cp_toolchain_search` lists the installations and starts none of them. An empty or incomplete list, a setting of KiCad that is not valid, and a library that cannot be examined refuse nothing. The mark `unsure` of the guard selects between this answer and the safe one, and each function of the header sets it.
- **Accepted risk:** `simulate system` can write its private directory into the libraries of a KiCad that the search did not find. It removes the directory at the end.
- Human review is pending.

## All analyzer annotations of version 1.0.0

This section completes the entries above. It does not claim approval. A script compared each `NOLINT` in `engine/src` and `engine/include` at 1be43991 with this document. An entry counted if it named the rule and the file, or the rule and the new sources of its ticket. The tests, the fuzz harness and the benchmark are not in the numbers.

| Rule | Marks | Files | Reason | Risk |
| --- | ---: | ---: | --- | --- |
| `bugprone-easily-swappable-parameters` | 1,036 | 269 | A function has parameters of one type next to each other, for example two indexes. The order is that of the related functions. | A caller can exchange two values, and the compiler does not report it. Only the tests find it. |
| `cppcoreguidelines-avoid-non-const-global-variables` | 158 | 78 | Large objects are static, because the stack is limited and there is no dynamic allocation. The other ones are the `environ` of the system, records of signals, and hooks and counters of test builds. | The objects are not safe for more than one thread, and a function can find data of an earlier call. One process runs one command, and the MCP server runs one operation at a time. |
| `concurrency-mt-unsafe` | 7 | 2 | `getenv`, `setenv`, `unsetenv` and three calls of `readdir` in `platform/posix.c`, and `gmtime` in `decision_record.c` for the date of a decision. ISO C11 without its optional Annex K has no other function for `gmtime`. | With a second thread, the result can be wrong. The engine has one thread, and it uses the result of `gmtime` at once. |
| `readability-avoid-nested-conditional-operator` | 1 | 1 | `order_net_pin` in `expectation.c` gives -1, 0 or 1 in one line. | Style only: the line is more difficult to read. |
| `readability-non-const-parameter` | 1 | 1 | `cp_expect_write` in `expectation.c` writes the digest to its parameter `e` through another function. A tool that does not see this can ask for `const`, and that would be wrong. | Style only. |

The policy in `.clang-tidy` does not select the last two rules. So these two marks have no effect now, and a later change can remove them.

The comparison found these marks without an entry. The table above is their entry:

- **`bugprone-easily-swappable-parameters`:** 181 marks in 52 files: `check_rules.c` (5), `circuit.h`, `circuit_inspect.c` (2), `decision_log.c` (2), `decision_record.c` (3), `finding_state.c` (9), `inspect.c`, `json_write.h`, `kicad_adapter.c` (3), `label_pairs.c` (2), `net_bus.c` (3), `net_graph.c` (3), `net_members.c` (13), `net_names.c` (7), `net_sheet.c` (5), `net_state.c` (5), `object_inputs.c` (2), `project_inputs.c` (4), `requirements_operation.c`, `review_affected.c` (3), `review_decide.c` (3), `review_find.c` (7), `review_input.c` (7), `review_items.c`, `review_report.c`, `review_rows.c`, `review_show.c`, `simulate.c` (3), `simulate_run.c` (18), `spice_bench.c` (6), `spice_bench_check.c` (2), `spice_bind.c` (15), `spice_deck.c`, `spice_deck.h`, `spice_element.c`, `spice_expression.c`, `spice_measure.c`, `spice_model.c` (4), `spice_model.h`, `spice_names.c` (2), `spice_notes.c` (5), `spice_raw.c`, `spice_scope.c` (3), `spice_syntax.c` (4), `symbol_pins.c`, `vary_check.c` (2), `vary_math.c` (2), `vary_notes.c` (2), `vary_run.c`, `vary_samples.c` (2), `vary_stats.c` (3), `vary_study.c` (3).
- **`cppcoreguidelines-avoid-non-const-global-variables`:** 27 marks in 11 files: `decision_log.c` (4), `decision_record.c`, `platform/stop_posix.c` (2), `platform/stop_win32.c` (2), `review_affected.c` (3), `review_cli.c` (4), `review_find.c` (6), `review_input.c`, `review_sign.c` (2), `simulate_cli.c`, `vary_cli.c`.
- **`concurrency-mt-unsafe`:** `gmtime` in `decision_record.c`, and `setenv` and `unsetenv` in `platform/posix.c`.
- **Both `readability` rules:** the two marks in `expectation.c`.

A number in parentheses is the number of marks in the file. This command gives the numbers of the table:

```sh
git grep -h -o -E 'NOLINT(NEXTLINE)?\([^)]*\)' -- engine/src engine/include | sed 's/.*(//' | sort | uniq -c
```

[The list for the maintainer](release-exceptions-1.0.0.md) explains the exceptions without the terms of C. The maintainer accepted them for version 1.0.0: see the record below. The human review of the code is still pending.

## Human review record

| Revision | Reviewer | Decision | Date | Notes |
| --- | --- | --- | --- | --- |
| Pending candidate | Pending human reviewer | Pending | Pending | Historical ticket #3 11-source record; the sources added by tickets #4, #5 and #6 remain pending human review. No human review or waiver is recorded. |
| `97844d3f`, version 1.0.0 | Maintainer | Accepted the list of exceptions and risks for version 1.0.0 | 2026-12-30 | An agent asked if the maintainer accepts [the list](release-exceptions-1.0.0.md), and the answer was ["yes"](https://github.com/Gopalzz-work/copperline/issues/140#issuecomment-8210118915). An agent wrote this row. It is not a review of the code. No person with knowledge of C has reviewed the code (item 23). |
| Pending candidate | Pending human reviewer | Pending | Pending | No human review recorded for ticket #53. The maintainer accepted only the [allocation exception](#one-allocation-for-an-open-board). |
