# Native verifier: scope and limits

This is a single-threaded C11 host tool for reviewed local projects. It is not a safety controller, a sandbox or a qualified compiler. Do not use its exit status as the only release gate.

## Design

- The command line selects a fixed pipeline. There is no command string, shell interpreter or installation step. Only the firmware pipeline calls Arduino CLI. It checks local indexes and passes compile arguments only. CMake files, presets, tests, package hooks and tool binaries are executable code. Review them and the environment first. Never select a hardware target as a host project.
- The main thread owns one fixed workspace. JSON tokens refer to its current input only. An iterative parser limits nesting and token count. Numeric input is range checked before multiplication. Duplicate keys, embedded NULs and truncation fail closed. Use ASCII keys and paths. The parser rejects Unicode escapes outside ASCII.
- Recoverable checks return an error or a failed step. They do not depend on debug assertions. Fixed capacities and argument budgets have build-time checks. No CLI source calls a heap allocator. This does not bound memory inside the C runtime, OS, external tools or build scripts.
- Input limits: 4 MiB, 32767 tokens, 32 JSON levels and 128 keys per object. Project limits: 8 boards, 8 coverage binaries and 512 project source entries. Process limits: 31 arguments including the executable, 1023 bytes per argument and 48 report steps. Shorter OS path limits can apply. The CLI rejects unsupported input rather than truncating it. The input limit does not cap on-disk tool output. Use a private temporary volume with space and time limits.
- CMake must produce absolute file names and command strings. The verifier checks selected project entries. It skips conventional dependency and output folders, nested repositories, submodule paths and up to 32 configured exclusions. Check ownership and nonstandard paths before trusting the scope. The path list has 96 slots including submodules. Filtering does not sandbox builds or isolate dependencies from runtime tests. It rejects response files and checks known instrumentation flags. It cannot inspect compiler wrappers, target-specific link rules, runtime overrides or unexecuted paths. Review those separately.
- Normal and diagnostic builds use different trees. A successful tool exit alone does not establish a complete CTest run, coverage, fuzz feedback or section sizes. A malformed or oversized measurement fails. Static RAM excludes stack, heap and interrupts.

## Desktop exceptions to review

| Location | Reason and residual risk | Check |
| --- | --- | --- |
| main, platform adapters | The C and OS argument and environment interfaces require pointer vectors. Only the process adapters use these vectors. The POSIX environ declaration is OS-owned. The environment access exceptions apply only to this single-threaded tool. | Test paths with spaces, a missing tool and fake board arguments. Review again before adding threads. |
| platform/posix.c and win32.c | The OS controls scheduling, allocation and I/O. The tool limits waits and cleans up the POSIX process group or Windows job. A process can detach or block in the OS. This is not a hard real-time guarantee. | Test a background child, a FIFO and unrelated fuzz targets on Linux. Use external isolation for untrusted builds. |
| src/json.c and tests | The application uses the C library for streams and string operations on bounded inputs. Library internals can allocate. Only the test harness aborts on a broken invariant. | Run CTest and the parser stress test under sanitizers. |
| All modules | Guard checks remain active in release builds. Assertion density and complete call-graph, stack and timing bounds require independent review. | Run the safety-critical clang-tidy profile, Cppcheck and a manual Power of Ten review. |

Use trusted absolute PATH entries. The Windows launcher accepts local drive paths, printable ASCII, no embedded double quotes and no final backslash in an argument. It does not interpret command scripts. Temporary files can contain source paths and logs. Remove only the run directory that the report identifies.

## Advanced checks

The host simulation measures individual static frames, not aggregate stack or hardware behavior. Timings include startup and OS scheduling. The memory test covers one selected executable. For a proof, inspect the harness, properties, reachability, assumptions and bounds. Mutation results apply only to the supplied pair and the generated inputs. Review the complete logs before any safety decision.

## Repeatable checks

Build from this directory with a new external build directory. Keep the source tree for the fallback policy.

```sh
cmake -S . -B ../native-build -G Ninja
cmake --build ../native-build
ctest --test-dir ../native-build --output-on-failure
```

For a separate host-only Clang stress test on Linux:

```sh
CC=clang cmake -S . -B ../parser-check -G Ninja -DC_CPP_FUZZ=ON
cmake --build ../parser-check --target parser_fuzz
mkdir -p ../parser-check/corpus
cp ../parser-check/compile_commands.json ../parser-check/corpus/database
../parser-check/parser_fuzz -runs=100000 -timeout=5 -max_len=65536 -artifact_prefix=../parser-check/ ../parser-check/corpus
```

Use an external path instead of the example siblings if they would put generated files inside the project. A clean test only covers the code and inputs exercised. No automated result proves MISRA, Power of Ten or CERT compliance.
