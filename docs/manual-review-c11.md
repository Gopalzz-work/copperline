# Manual Power of Ten, CERT C and MISRA-informed review

Status: implementer review record prepared for ticket #3. Human reviewer acceptance is pending.
This is not a formal MISRA compliance assessment and grants no certification.

## Scope

Reviewed owned production C11 sources:

- `engine/src/main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c` and `text.c`.
- `engine/src/platform/list_common.c`, `platform/posix.c` and `platform/win32.c`.
- `engine/src/board_*.c` for ticket #53. See [the board reader](#board-reader-ticket-53).
- `engine/src/view_*.c` and `engine/src/png_write.c` for ticket #59. See [board pictures](#board-pictures-ticket-59).
- `engine/src/board_index*.c`, `board_inspect*.c` and `board_json.c` for ticket #54. See [the board index](#board-index-ticket-54).
- Public headers under `engine/include` and internal headers under `engine/src`.

Excluded from production claims: tests, the fuzz harness, the bundled verifier, the prototype fixture and generated build output. The Windows adapter compiles and runs in the required Windows MSVC matrix; the POSIX adapter runs in the Linux hosted jobs and local WSL checks.

## Power of Ten review

| Rule | Review result | Evidence and checks |
| --- | --- | --- |
| Simple control flow | No production `goto` or recursion. Loops are bounded by fixed budgets or by bounded input length. | `cppcoreguidelines-avoid-goto`, `misc-no-recursion` in `.clang-tidy`; `engine-static.sh`; parser replay and fuzzing. |
| Fixed upper bounds | All buffers are fixed at compile time. No variable-length arrays or unbounded scans. | `-Wvla`; `engine/src/cp_limits.h`; limit tests in `installed_limits`; parser fuzz harness caps input at 1 MiB. |
| No dynamic allocation after initialization | Production engine sources contain no `malloc`, `calloc`, `realloc` or `free`, except [one allocation for an open board](#one-allocation-for-an-open-board). Other storage is fixed buffers and caller-owned arrays. | `cppcoreguidelines-no-malloc`; source scan; ASan+UBSan run. |
| Short functions | Functions stay within the 60-line, 60-statement and nesting-3 limits. `collect_power_defs` in `sexpr.c` exceeded the limit and was split into `collect_power_group` plus the scan. | `readability-function-size`; `engine-static.sh`; `unit_path_join` power-symbol semantics test. |
| Assertions (rule 5) | Literal assertion count is 0: no `assert`, `static_assert`/`_Static_assert` or `NDEBUG` conditional exists in the 11 production C files or 11 headers. Validation is instead unconditional runtime checking: 95 explicit error-reporting call sites (`cp_error_set` and `set_*error` helpers) plus Boolean and status-returning checks in the JSON, S-expression, adapter, report and platform modules. Every failure returns a defined status and preserves project and library bytes. The desktop exception, risk and tests are recorded below. | Source scan of `engine/src` and `engine/include`; `test_text.c`; `unit_path_join`; `installed_limits`; `installed_settings`; `installed_invalid_input`; `installed_temp_confinement`; POSIX and Win32 fault tests; `fuzz_replay`; ASan+UBSan and Release build jobs. |
| Low nesting | Top-level helpers keep nesting at most three. Directory listing and power-definition helpers split complex steps. | `readability-function-size.NestingThreshold`; `engine-static.sh`; #2 regression tests remain in the production job. |
| Restrict scope and visibility | File-local helpers are `static`. Public interfaces are limited to headers and the declared adapter operations. | Source review; `engine/include/copperline/copperline.h`; adapter headers. |
| Check return values and parameters | Returned status, error and limit values are checked at API boundaries. Validation remains active in release builds. | `bugprone-unused-return-value`; `-Werror`; release builds in the hosted matrix; `unit_path_join` guard-byte tests. |
| Limited preprocessor use | Headers use include guards. Preprocessor macros select platform adapters and compile-time version/profile data; macros do not hide control flow. | Source review; generated `copperline_build_profile.h` contains only string/table constants. |
| Indirection and callbacks (rule 9) | Core logic limits pointer dereference to one level and uses caller-owned structs and fixed arrays. Bounded OS exceptions are the `argv` vectors and `const char *const *argv` in the spawn adapter (at most 8 entries including `argv[0]`, NULL-terminated, copied into fixed storage before launch) and the read-only `extern char **environ` passed to `posix_spawn`. Fixed two-dimensional arrays such as `names[][CP_NAME_CAP]` pass with an explicit count and maximum. Production engine sources contain no function pointers, callbacks, virtual dispatch or macro-hidden dereferences. The only function-pointer hook, `cp_test_capture_hook` in `platform/win32.c` with `cp_test_set_capture_hook`, is compiled only into the Windows fault-test target under `COPPERLINE_TEST_WINDOWS` and is cleared to NULL after the redirect test. | `unit_posix_faults`; `unit_win32_faults`; `installed_subprocess_capture`; `installed_temp_confinement`; `unit_path_join`; source review. |
| Compile warnings as errors and analyze | GCC/Clang builds use `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror -Wstrict-prototypes -Wvla`; MSVC uses `/W4 /WX`. | Hosted engine matrix (Linux GCC/Clang, macOS Apple Clang, Windows MSVC; Debug and Release); `engine-static.sh` runs clang-tidy and Cppcheck. |

### Rule 5 assertion inventory and desktop exception

**Inventory and scope.** Reviewed scope: 11 production C source files (`main.c`, `inspect.c`, `toolchain.c`, `kicad_adapter.c`, `sexpr.c`, `json_parse.c`, `report.c`, `text.c`, `platform/list_common.c`, `platform/posix.c`, `platform/win32.c`) and 11 headers (`engine/src/*.h`, `engine/src/platform/platform.h`, `engine/include/copperline/copperline.h`). Counts in that scope: `assert` = 0, `static_assert`/`_Static_assert` = 0, `NDEBUG` references = 0, assertion macros per function = 0. Validation is explicit and unconditional: 95 error-reporting call sites (`cp_error_set` and `set_*error` helpers) plus Boolean and status-returning checks in the JSON parser, S-expression parser, KiCad adapter, report writer and OS adapters. Parsers reject depth, token, encoding and size overruns; public boundaries return `CpError` with category, reason, message and a nonempty recovery string; platform adapters return bounded status codes. Recovery never writes design or library files.

**Desktop exception.** Reason: Copperline is a desktop read-only inspection CLI whose failures are reported to an agent or person. An aborting `assert` gives no recovery and hides the machine-readable error; explicit checks return stable JSON errors and remain active in Release builds even though CMake Release adds `-DNDEBUG`. Risk: an internal invariant violation that external input cannot reach is not trapped by a debug assertion; it relies on tests, strict warnings, static analysis, fuzzing and sanitizers, so this is an accepted gap, not proof of absence. Tests: `test_text.c`, `unit_path_join`, `unit_posix_faults`/`unit_win32_faults`, `installed_limits`, `installed_settings`, `installed_invalid_input`, `installed_temp_confinement`, `installed_s6_*` environment cases, `fuzz_replay`, ASan+UBSan and hosted Release builds. This record does not claim compliance or certification.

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

## Board reader (ticket #53)

Reviewed files: `board_format.c`, `board_lex.c`, `board_number.c`, `board_read.c`, `board_workspace.c`, `board_edit.c`, `board_copy.c`, `board_report.c`, `board_cli.c` and their headers.

### One allocation for an open board

- **Rule:** no dynamic memory (Power of Ten rule 3, `cppcoreguidelines-no-malloc`).
- **Exception:** `board_workspace.c` calls `malloc` one time when it opens a board and `free` one time when it releases it. No other file allocates memory. Both calls have a `NOLINTNEXTLINE` comment.
- **Reason:** boards have a size from some kilobytes to more than 80 MB. A fixed buffer for the 256 MiB limit would use that memory for each small command.
- **Bounds:** the size comes from the open file handle. It is checked against the limit before the allocation. The allocation has 128 additional bytes for one edit. An indexed open (#54) uses the same allocation for more free bytes and for the board index. Both shrink near the limit, so no allocation is larger than 256 MiB and 128 bytes. The pointer never moves, so no pointer into the board becomes invalid.
- **Failure:** the command returns exit `7` with the reason `out_of_memory`. A file that grows or shrinks during the read is refused.
- **Risk:** a system can promise memory that it does not have and stop the process later. The original board and existing files stay unchanged, but a staging directory can remain.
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

## Board pictures (ticket #59)

Reviewed files: `png_write.c`, `view_board.c`, `view_canvas.c`, `view_cli.c`, `view_draw.c`, `view_facts.c`, `view_frame.c`, `view_label.c`, `view_names.c`, `view_object.c`, `view_report.c`, `view_ring.c`, `view_say.c`, `view_scene.c`, `view_text.c` and their headers.

| Subject | Finding |
| --- | --- |
| Memory | No allocation. One static picture of 16,013,976 bytes on Linux x64, below the 16 MiB limit for a separate object. A new part of `CpView` must fit in the 760 KB that remain, or go to the shared command storage. A picture is at most 1,280 × 1,280 pixels, and a PNG file at most 3 MiB. |
| Integer safety | Positions are 64-bit differences of 32-bit nanometres. The frame changes them to 1/64 pixel and limits them before the conversion to 32 bits. |
| Floating point | Only the points of arcs, curves and rotated pads, and lengths, use binary64. Each statement has one multiplication or division, so a compiler in ISO C mode cannot join it with an addition. GCC in GNU mode can: keep `C_EXTENSIONS OFF`. The square root is Copperline code. The view files use no function of the C mathematics library, because its results can differ between systems. They get the points of turned pads from `cp_board_rotate`, which uses `sin` and `cos`: a difference of 1 nm is possible there. |
| Loops | Each loop has a bound from the board index, the canvas or a constant. `CP_CANVAS_MAX_WORK` limits the total work of one picture. The search for the ring of a via first uses marks for 0.5 mm squares, so 100,000 vias of one net do not compare each via with each other via. |
| Output | A picture goes to a new file. An existing file is refused. A file that is not complete is removed. The size is compared after the write, not the content. An interrupted program can leave a part of a new file. |
| Text from a board | `view_say.c` writes `?` for bytes that are not valid UTF-8, for control characters and for marks that change the direction of a text. A name with a letter that has no shape is not drawn and counts as missing. |
| Suppressions | None. |
| Evidence | `unit_view` reads each PNG with a separate decoder and compares areas with calculated values. `unit_view_board` writes small boards and has a test for each problem that the first independent review found. `installed_view` compares the picture hashes on each platform. |

## Board index (ticket #54)

Reviewed files: `board_index*.c`, `board_inspect*.c`, `board_json.c`, the changes in `board_workspace.c`, `board_report.c` and `board_cli.c`, and their headers.

| Subject | Review result |
| --- | --- |
| Memory | The index uses the one allocation of the board. `cp_board_index_build` first counts all records, then it checks that their arrays fit, and then it stores them. A store function checks its capacity again. If the space is too small, the result is `limit_exceeded`. |
| Alignment and object types | The start of the index memory is a multiple of 16 bytes, and each array starts at a multiple of 16 bytes. The memory comes from `malloc`, so it takes the type of the stored records. Each array keeps one record type until the next build. |
| Recursion and loops | A field reader calls the reader of its child list. The depth is fixed by the functions, not by the board. Each loop reads at least one token or visits a counted record. `cp_board_field_skip` counts the open lists and the bytes. |
| Integer safety | Offsets and record numbers use `uint32_t`. A board has at most 256 MiB, and each record needs at least two bytes of it, so no count can wrap. Sums of coordinates use `int64_t` and are limited to `int32_t`. |
| Update | The old records after a change move inside their arrays, and their offsets and record numbers change by the same amount. The tests compare the result with a new index, field by field. A change outside the known cases builds a new index. |
| Floating point | Angles, ratios and the boxes of rotated objects use `double` with `sin`, `cos`, `sqrt` and `ceil` from the C library. Results round to whole nanometres and are checked for the range before the conversion. |
| Accepted boards only | The index reader expects a board that `cp_board_read` accepted. For other text it stops with an error, and it never reads outside the text. The fuzz mode `board-index` checks this. |
| Output | Texts from the board are escaped in JSON and cut after 128 bytes, at a character boundary. Pages limit a reply to 3,000 or 16,000 bytes. |
| Unmeasured copper | Copper without an outline is counted. A later clearance check must refuse a complete result if this count is not 0. |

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
| Pending candidate | Pending human reviewer | Pending | Pending | No human review or waiver recorded for ticket #53, which includes the allocation exception. |
