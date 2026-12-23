# Manual Power of Ten, CERT C and MISRA-informed review

Status: historical implementer review record prepared for ticket #3. Human reviewer acceptance is pending.
This is not a formal MISRA compliance assessment and grants no certification.

## Scope

### Historical ticket #3 inventory (11 sources, 11 headers)

The reviewed owned production C11 sources in the historical ticket #3 record are:

- `engine/src/main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c` and `text.c`.
- `engine/src/platform/list_common.c`, `platform/posix.c` and `platform/win32.c`.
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

- `platform/posix.c`: `getenv`, `readdir`, `environ` and test fault counters. `getenv`/`readdir` are C library interfaces with no portable thread-safe replacement; fault counters are compile-time test hooks. The engine creates no threads.
- `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`: `bugprone-easily-swappable-parameters` on functions with adjacent fixed buffers or flags. Parameter order is fixed by the module API and covered by installed tests on both platforms.
- `sexpr.c`: `bugprone-easily-swappable-parameters` on `move_tail`, which has two offsets and a count. Shorter, equal and longer edits in `installed_roundtrip_line_endings` cover their order.
- `roundtrip.c`: `cppcoreguidelines-avoid-non-const-global-variables` on `rt_planned_sheet`, the copy (at most 16 MiB) of the edit sheet at planning time. It is static because it is too large for the stack. One run of the command uses it, and the engine has one thread. `installed_roundtrip_integrity` covers each comparison with it.
- `roundtrip.c`: `bugprone-easily-swappable-parameters` on `rt_check_staged` and `rt_verify_staged`, which have the staging name and the staging path. The order is the same as in the other staging functions.
- `platform/posix.c`: `<signal.h>` and one SIGPIPE handler with an empty body (MISRA C signal guidance). It makes a write to a pipe without a reader return an error. A handler is used because an ignored signal is inherited by `kicad-cli`. The handler reads and writes no data. Human reviewer acceptance is pending.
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

## Ticket #12 inventory and evidence

This section records the additions of ticket #12. It does not claim approval.

| Item | Inventory after ticket #12 | Notes |
| --- | ---: | --- |
| Owned production C sources | 71 | 46 before ticket #12 plus 25: `engine/src/uuid.c`, `sexpr_walk.c`, `sheet_read.c`, `sheet_nets.c`, `schem_cli.c`, `schem_define.c`, `schem_files.c`, `schem_generate.c`, `schem_layout.c`, `schem_model.c`, `schem_parts.c`, `schem_plan.c`, `schem_report.c`, `schem_run.c`, `schem_text.c`, `schem_verify.c`, `schem_write.c`, `circuit_values.c`, `library_convert.c`, `library_guard.c`, `schem_diff.c`, `schem_previous.c`, `schem_source.c`, `schem_values.c` and `symbol_children.c`. |
| Headers | 54 | 37 before ticket #12 plus 17: `schem.h`, `schem_cli.h`, `schem_layout.h`, `schem_plan.h`, `schem_run.h`, `schem_symbol.h`, `schem_text.h`, `schem_verify.h`, `schem_write.h`, `sexpr_walk.h`, `sheet_read.h`, `uuid.h`, `library_convert.h`, `library_guard.h`, `schem_diff.h`, `schem_values.h` and `symbol_children.h`. |
| Owned static and coverage sources | 70 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the token walk of `kicad_library.c` moved to `sexpr_walk.c`, and the library reader and the sheet reader use it. The part check, the toolchain discovery, the staged publication and the JSON writer are the existing ones.
- **Separate proof:** `schem_verify.c` compares the design with the result of `sheet_read.c` and `sheet_nets.c`. They read only the staged files and use no position of the writer. They share the S-expression tokenizer, the text functions and the library reader with it. `schem_source.c` compares each embedded definition with the installed library file.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. All loops use a fixed budget or the length of a bounded input. Nets are sets in a fixed array. The operation object is static, because one process runs one command.
- **Stack:** the largest frame of the new sources is 8792 bytes, in `cp_schem_publish` with Clang 18 and `-O3`, and 8032 bytes with GCC 13.3.0. Before the reduction it had 15960 bytes with Clang. The deepest path of `generate schematic` has 28424 bytes, and the deepest path of the MCP server has 26184 bytes (GCC, `-O3 -fcallgraph-info=su`, without the C library). The budgets are less than 16384 bytes for one function and less than 32768 bytes for one path. MSVC was not measured.
- **Stack of `roundtrip` at ticket #12** (ticket #16 [corrected it](#ticket-16-inventory-and-evidence))**:** `cp_roundtrip_run` has 256 bytes with GCC (before: 178256), because its tree and plan are static. These frames are above the budget: `rt_run_copy_stage` (42320 bytes with GCC `-O3`, 33528 bytes with Clang), `rt_verify_staged_inventory` (26672 bytes with GCC `-O2`), `rt_tree_scan_dir` (20144 bytes), and `rt_stream_copy` and `rt_hash_open_file` (16512 bytes). The deepest path has 62936 bytes. They are older than ticket #12. The command runs in the main thread only, and it is not part of the server.
- **Static storage:** the operation objects of the command have about 392 MB, mostly for the generator (184 MB) and for the limits of `inspect` (62 MB). It is zero storage, so the system gives memory only for the pages that a run uses.
- **Texts:** `text.c` has one UTF-8 decoder and one JSON escape function, and each reader and each report writer uses them. A buffer for a text has 512 bytes, which is 127 characters of four bytes. A text that does not fit is refused, and no function cuts one. `cp_platform_arguments_ok` refuses a Windows command line with characters outside ASCII, because the C runtime changes them to the ANSI code page without an error. This function was not compiled locally.
- **Physical pin numbers:** the importer keeps each entry of `copperline_pin_numbers` in the workspace and counts it only when the record is complete. The search by `pin_number` needs its order, so the order by physical number comes after it. The sort has at most 2048 pins.
- **OS calls:** the new sources contain no OS call. `platform/` has one new function, `cp_platform_path_identity`, which gives the device and inode, or the volume and file ID, of a directory. It opens the directory for its attributes only. `library_guard.c` treats a destination without an identity as protected.
- **Exact values:** `schem_values.c` converts and compares decimal digits. It calculates with no floating-point number. Only for a JSON number with 16 digits or more, `strtod` gives the nearest `double` of the number and of its short decimal, and the code compares the bits of the two. The rule needs a binary64 `double` (`_Static_assert`) and a correctly rounded `strtod`, as in glibc, the macOS library and the Microsoft runtime.
- **Conversion of a library:** `library_convert.c` compares hashes of each part of a symbol without the elements of the format. The units use the sum of the hashes of their items, because KiCad can write them in another order. `roundtrip.c` has two static buffers of 4 MiB for it.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, on `property_value` in `sexpr.c`, `cp_text_clean` in `text.c` and `first_pin_text` in `circuit_graph.c`, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects, in `main.c` and `roundtrip.c` also for the round trip.
- **Accepted risk:** the hashes in the manifest find accidental changes. They do not resist a person who makes a collision on purpose.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck 2.13 with zero findings, the 21-mode `fuzz_replay` and a libFuzzer run of the three new modes. AFL++, MSVC and the hosted jobs did not run locally. Human review is pending.

## Ticket #14 inventory and evidence

This section records the additions of ticket #14. It does not claim approval.

| Item | Inventory after ticket #14 | Notes |
| --- | ---: | --- |
| Owned production C sources | 86 | 71 before ticket #14 plus 15: `engine/src/schem_arrange.c`, `schem_body.c`, `schem_layout_bank.c`, `schem_layout_check.c`, `schem_layout_detail.c`, `schem_layout_plan.c`, `schem_layout_simple.c`, `relayout_blocks.c`, `relayout_cli.c`, `relayout_files.c`, `relayout_groups.c`, `relayout_map.c`, `relayout_place.c`, `relayout_report.c` and `relayout_run.c`. |
| Headers | 60 | 54 before ticket #14 plus 6: `schem_arrange.h`, `schem_layout_bank.h`, `schem_layout_parts.h`, `relayout.h`, `relayout_blocks.h` and `relayout_map.h`. |
| Owned static and coverage sources | 85 | `platform/win32.c` stays in the Windows MSVC job. |

- **Separate proof:** `schem_layout_check.c` compares the finished drawing with the rules and uses no rule of the placement. For a layout change, the sheet reader of ticket #12 finds the nets of the source and of the copy again. `relayout_map.c` finds the bytes of the coordinates, and each other byte must be equal.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. All loops use a fixed budget or the length of a bounded input. The search for groups compares each block with each other block and with at most 256 headings.
- **Stack:** the largest frame of the new sources is less than 10 KiB (`cp_relayout_publish`, GCC 13.3.0, `-O3`). The budget is less than 16384 bytes for one function.
- **Function pointers:** `UsePin`, `UseFolder`, `CpRelayoutPut` and the `CpReadFile` of the reader are exceptions from Power of Ten rule 9. Each one has a fixed set of static functions in the same source, or the writer of the staged copy, and the caller gives it directly.
- **Static storage:** the operation objects of the command have about 470 MB. It is zero storage, so the system gives memory only for the pages that a run uses.
- **OS calls:** the new sources contain no OS call. The copy uses the functions of `platform/` for the staged publication.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects.
- **Accepted risk:** the width of a text is an estimate from its number of characters. KiCad can draw a text with wide characters over the estimated area.

## Ticket #16 inventory and evidence

This section records the additions of ticket #16. It does not claim approval.

| Item | Inventory after ticket #16 | Notes |
| --- | ---: | --- |
| Owned production C sources | 89 | 71 before ticket #16 plus 18: `engine/src/check.c`, `check_cli.c`, `check_files.c`, `check_report.c`, `check_side.c`, `check_verdict.c`, `erc_report.c`, `expectation.c`, `finding_compare.c`, `index_sort.c`, `json_pull.c`, `kicad_run.c`, `netlist_read.c`, `schem_expect.c`, `sheet_marks.c`, `snapshot.c`, `snapshot_compare.c` and `xml_read.c`. |
| Headers | 68 | 55 before ticket #16 plus 13: `check.h`, `check_cli.h`, `erc_report.h`, `expectation.h`, `index_sort.h`, `json_pull.h`, `kicad_run.h`, `netlist_read.h`, `schem_expect.h`, `sheet_marks.h`, `snapshot.h`, `snapshot_compare.h` and `xml_read.h`. |
| Owned static and coverage sources | 88 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** the private copy and the re-save are those of `roundtrip`. The staging directory, the spawn adapter, the toolchain discovery, the S-expression walk, the JSON writer and the plan reader are the existing ones. `json_pull.c` reads a report of KiCad as a stream, because it can be larger than the JSON tree permits.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The XML reader has 16 levels and a budget of events. The sort in `index_sort.c` is a heap sort with a fixed number of steps. The operation objects are static, and the program has about 690 MB of zero storage. The system gives memory only for the pages that a run uses.
- **Stack:** the check calls the round trip, so the large buffers of the round trip and of the spawn adapter are now static. The deepest path of the command line has 29656 bytes (before: 46456), and the largest frame has 13312 bytes, in `circuit_json.c` (GCC 13.3.0, `-O3 -fcallgraph-info=su`, without the C library). No frame of the engine is above 16384 bytes. MSVC was not measured.
- **Function pointers (rule 9):** the comparison function of `index_sort.c` is a pointer with one level.
- **OS calls:** they are only in `platform/`. The spawn adapter got a limit for the memory and for the size of each output file, and a result for a signal. macOS has no memory limit.
- **Child process:** the private configuration and six environment variables go to `kicad-cli`. `cp_kicad_close` restores the variables. The process has one thread (CERT CON and ENV02-C).
- **Integer safety:** a position is an integer in nanometres. The comparison of findings uses steps of 100 nm, because the report rounds a position.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects, the known installations in `toolchain.c`, and the buffers in `platform/posix.c`.
- **Accepted risk:** the hashes find accidental changes. They do not resist a person who makes a collision on purpose, and they do not show who reviewed an expectation.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan with both, clang-tidy and Cppcheck with zero findings, the 25-mode `fuzz_replay`, a libFuzzer run of one minute for each of the four new modes, and 23 deliberate errors in the guards of the check, each found by a test.
- `platform/win32.c` was not compiled locally. AFL++ did not run locally. Human review is pending.

## Ticket #17 inventory and evidence

This section records the additions of ticket #17. It does not claim approval.

| Item | Inventory after ticket #17 | Notes |
| --- | ---: | --- |
| Owned production C sources | 127 | 89 before ticket #17 plus 38: `sha256.c`, `project_files.c`, `preview_binding.c`, `preview_files.c`, `command_text.c`, 16 `eval*.c`, `project_tx.c`, 4 `tx_*.c`, 6 `sheet_merge*.c` and 6 `upgrade*.c`. |
| Headers | 84 | 68 before ticket #17 plus 16. |
| Owned static and coverage sources | 126 | `platform/win32.c` stays in the Windows MSVC job. |

- **Reuse:** a preview copies the project with `roundtrip` and compares it with the readers of `check`. `eval` and `upgrade` use one preview directory (`preview_files.c`), one binding (`preview_binding.c`) and one quoting of a command (`command_text.c`). Only `project_tx.c` writes to a project.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The operation objects are static, and the program has about 1,040 MiB of zero storage. The system gives memory only for the pages that a run uses. The three commands use the one work storage of `check`.
- **Stack:** the largest frame of the new sources has 12288 bytes, in `preview_binding.c` (GCC 13.3.0, `-O3 -fstack-usage`). No frame of the engine is above 16384 bytes. MSVC was not measured.
- **OS calls:** they are only in `platform/`. `project_tx.c` moves files through pinned directory handles, and no move replaces a file. It has the lock of the transaction directory of the project (`fcntl` on POSIX, a file without sharing on Windows), so one process at a time changes a project. The system frees the lock when the process ends.
- **SHA-256:** `sha256.c` is tested with published values, also with one million bytes in parts. It finds changes. It does not show who confirmed a preview.
- **Test hooks:** `COPPERLINE_TEST_FAULTS` adds stops and failures for the transaction and the upgrade. The installed program does not have them.
- **Accepted risk:** the lock check finds a KiCad editor that has the project open at the start of a change, but it does not prevent a later start. Windows has no flush for the names in a directory. A board in a project is copied, and its content is not compared.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static operation objects.
- Local evidence includes strict builds with GCC and Clang, ASan plus UBSan, clang-tidy and Cppcheck, a stop at each step of an apply and of a recovery, 400 random projects with random edits, and a real upgrade from KiCad 10.0.8 to 10.0.9 with a profile for tests. The two builds write the same file formats, so no real change of a format was tested.
- `platform/win32.c` was compiled with MinGW-w64 and warnings as errors. No test ran on Windows locally. Human review is pending.

## Shared command storage

This section records a change of the static storage after ticket #17. It does not claim approval.

- **Reason:** Windows cannot start a program image of 2 GiB or more, and a usual Linux link fails near the same size. Each ticket added static objects. With all open tickets together, the estimate was about 1,850 MiB.
- **Change:** one process runs one command, so the large objects of `generate schematic`, `check schematic`, `check upgrade`, `generate expectation`, `upgrade`, `eval`, `check part` and `mcp` are members of one union, `CpCommandStorage` in `command_storage.h`. The program needs 516 MiB instead of 1,041 MiB (GCC 13.3.0, x86-64, Release). There is no dynamic allocation, no cast and no new `.c` file.
- **Why it is safe:** `main` starts one command and then the process ends. Objects that one command needs at the same time are in one struct. The object has static storage duration, so a command starts with zero bytes, as before. The MCP operations already shared one storage, and each of them prepares its own object.
- **Rule for new objects:** put an object of more than 16 MiB in `command_storage.h`. A command must not read the member of another command.
- **MISRA C:2012 Rule 19.2 (advisory, `union`):** deviation for this storage and for the earlier union of the MCP operations. No code reads a member through another one.
- **Scope (Power of Ten rule 6):** the storage has external linkage, so that each command file can name its own member. Before, each object was visible in one file only. `check_cli.c`, `eval_cli.c`, `mcp_run.c`, `native_run.c`, `part_cli.c`, `relayout_cli.c`, `schem_cli.c` and `session.c` are the only files that name it.
- **Limit:** `installed_image_size` reads the size from the ELF, PE or Mach-O header of the installed program and fails at 1,280 MiB.

## Ticket #26 inventory and evidence

This section records the additions of ticket #26. It does not claim approval.

| Item | Inventory after ticket #26 | Notes |
| --- | ---: | --- |
| Owned production C sources | 152 | 127 of ticket #17, 15 of ticket #14 and 10 new: `session.c`, `sheet_reuse.c`, `toolchain_cache.c`, `relayout_select.c`, `native_lookup.c`, `native_compare.c`, `native_preview.c`, `native_run.c`, `native_report.c` and `native_cli.c`. |
| Headers | 94 | 84 of ticket #17, `command_storage.h`, 6 of ticket #14 and 3 new: `session.h`, `toolchain_cache.h` and `native.h`. |
| Owned static and coverage sources | 151 | `platform/win32.c` stays in the Windows MSVC job. |

- **Data between requests:** only `session.c` and `toolchain_cache.c` keep data between requests. Each request compares all bytes of the project files and of the KiCad files before it uses the data. No decision uses a time stamp. A sheet that failed to parse, and an installation whose program is a script, are never kept.
- **Late results:** the session compares all files again after the result. If one differs, the report has no result.
- **Separate proof:** `native_compare.c` compares the edited project with the project before the edit. The tests compare each warm report with the report of an empty session, and all nets of the benchmark project with the netlist of KiCad.
- **Loops and storage:** the new sources have no recursion, `goto`, dynamic allocation or variable-length array. The session keeps two project models and the bytes of the files (306 MiB), and the KiCad files (64 MiB). The session is in `command_storage.h`, beside the union of the MCP operations, because another operation can run between two calls. With #14 and #26, the program needs 798 MiB. The system gives memory only for the pages that a run uses: a server with the project of 5,000 parts had 85 MiB on Linux. Windows was not measured. It can count the zero storage as committed memory at the start of a process.
- **OS calls:** the new sources contain no OS call.
- **Shared storage of `relayout`:** its object of 85 MiB is now also a member of `CpCommandStorage`.
- **Test hooks:** `COPPERLINE_TEST_FAULTS` adds one function that the session calls before the last comparison. The installed program does not have it.
- **Accepted risk:** the libraries that `kicad-cli` loads are not compared, so no operation that runs KiCad uses the session. A person can change a file after the last comparison.
- **Analyzer annotations for reviewer acceptance:** `bugprone-easily-swappable-parameters` in the new sources, and `cppcoreguidelines-avoid-non-const-global-variables` for the static session and report objects.
- Human review is pending.

## Human review record

| Revision | Reviewer | Decision | Date | Notes |
| --- | --- | --- | --- | --- |
| Pending candidate | Pending human reviewer | Pending | Pending | Historical ticket #3 11-source record; the sources added by tickets #4, #5 and #6 remain pending human review. No human review or waiver is recorded. |
