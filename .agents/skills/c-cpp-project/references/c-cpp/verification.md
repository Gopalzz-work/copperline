# Local verification CLI

Use only trusted projects, presets and tools. Builds, tests, board hooks and fuzz targets execute project code.
The CLI uses local tools and never installs dependencies. It disables CMake FetchContent downloads and Arduino update notifications.
It checks local Arduino indexes before compilation. This is not a network sandbox. Use OS isolation if disconnection is mandatory.

Build the native C11 CLI with CMake 3.22+ and Ninja. From the project root, run:

```sh
cmake -S .agents/skills/c-cpp-project/tools -B ../c-cpp-build -G Ninja
cmake --build ../c-cpp-build
ctest --test-dir ../c-cpp-build --output-on-failure
../c-cpp-build/c-cpp doctor
```

For a checkout, use its cli directory as the source. Use `--project DIR` to select a different project.
Keep the source tree for the fallback policy. Rebuild after a move. Use only trusted absolute PATH entries and a private temporary directory.
Use printable ASCII paths without quotes. Use forward slashes in the configuration. Do not use parent steps or links to external files.

| Command | Automated evidence |
| --- | --- |
| `compare` | Check paired timings, output hashes and peak memory. See [benchmarks](benchmarks.md). |
| `doctor` | Inventory only. Missing tools are advisory. A version does not prove runtime support. |
| `local` | Follow the project verification profile. Default: full `verify`. Opt-in: functional `test`. |
| `check` | Normal host build, CTest, lint, configured style and selected boards. |
| `test` | Normal host build and a nonempty passing CTest run. |
| `lint` | Build, clang-tidy, Cppcheck, optional cognitive complexity and style checks. |
| `format` | Check formatting without changes. Requires a project style. |
| `sanitize` | ASan and UBSan together. TSan runs separately if threaded. |
| `coverage` | Clang source coverage from fresh tests. Requires a list of binaries. |
| `fuzz` | A bounded libFuzzer run with coverage feedback. Requires a project harness. |
| `firmware` | Compile configured sketches for each board. Never upload. |
| `focus --file src/main.c` | Check one compiled source with clang-tidy after a fresh build. Not a full run. |
| `memory` | Run Valgrind Memcheck on the selected host test. |
| `profile` | Check nine program runs against an output and a time limit. |
| `simulate` | Check a host model, including static GCC stack frame reports. |
| `mutate` | Compare a supplied mutant and a reference on generated inputs. |
| `prove` | Check a C harness with CBMC or Frama-C Eva. |
| `verify` | Run check, host sanitizers and configured extra checks. List manual reviews separately. |

See [extra checks](advanced.md) for the settings and limitations. See [agent use](agents.md) for compact reporting. Standalone `compare` and `focus` are not part of `verify`.

## Where verification runs

Use `c-cpp local --project DIR --json` from a trusted checkout. Select the directory containing `.c-cpp.json`, not a nested CMake directory. The JSON report names the requested command and the effective `pipeline`.

- Omit `verification` or set it to `"local"` for full verification on this computer.
- Set `"verification": "github-hosted"` for a host-only CMake project with a separate GitHub-hosted workflow. Local work requires the normal build and a nonempty passing CTest suite. A missing host, configured boards or an unknown value make the setting invalid.
- A functional pass returns exit 0 for that scope only. The report marks GITHUB-HOSTED as SKIPPED. The CLI does not contact GitHub, install a workflow, change branch protection or grant permission to merge. Require all hosted checks for the reviewed revision and a separate human review.
- Explicit `verify`, `check`, `test` and specialist commands keep their original meanings. Run `verify` in a supported hosted toolchain, never `local` as the full gate. The benchmark setting `profile` is independent.

## Source ownership

Check coding rules only on project-owned code. Do not edit excluded code to meet a rule. Keep checking the project's integration code. Report genuine build errors, test failures and runtime faults even if a dependency is involved.

- Skip directory components `third_party`, `third-party`, `thirdparty`, `vendor`, `external`, `deps`, `_deps`, `node_modules`, `vcpkg_installed`, `.pio`, `generated`, `build`, `cmake-build-*`, `CMakeFiles`, `out`, `.agents`, `.pi` and `.git`. Skip nested Git repositories and submodule paths listed in standard `.gitmodules` path entries.
- Add up to 32 exact, project-relative file or directory paths to `exclude` in `.c-cpp.json`. Use forward slashes, no glob patterns, absolute paths or dot steps. Example: `{"exclude":["libs/legacy-sdk","drivers/vendor-sdk"]}`. Directory names and configured prefixes match complete components, case-insensitively. List other generated files or downloaded sources here. Ownership cannot be inferred from arbitrary filenames.
- CMake builds the full project. The verifier selects owned compile entries for lint, format, focus and instrumentation evidence. A normal build and CTest can run with no owned sources. Lint cannot pass without owned sources. The verifier treats excluded Arduino warnings as external. Errors still fail. Whole-binary measurements, runtime tests and project compiler options still apply.
- clang-tidy checks main sources. Cppcheck reads a filtered database. The verifier checks the reported file of each finding against the same ownership rules. Review project-owned headers separately. For nonstandard include spellings, check the reported paths. Other tools and direct analyzer runs do not read these exclusions.

## Project settings

Without a config file, the CLI uses a root CMakeLists.txt. It never guesses a board.
Create `.c-cpp.json` at the project root to specify targets and budgets. Only include applicable fields. Example:

```json
{
  "host": "host",
  "preset": "local-debug",
  "threaded": true,
  "complexity": 20,
  "coverage": { "binaries": ["tests/unit"], "minLines": 85 },
  "fuzz": { "target": "packet_fuzz", "binary": "tests/packet_fuzz", "runs": 1000 },
  "boards": [
    { "sketch": "firmware", "fqbn": "arduino:avr:uno", "flash": 30000, "ram": 1500 },
    { "sketch": "firmware", "fqbn": "arduino:avr:mega", "flash": 240000, "ram": 7000 }
  ]
}
```

- Set `host` to the relative CMake directory or `false` for firmware only. Use a single-configuration generator that exports compile_commands.json. The default is Ninja. Use CMake 3.22 or newer. Use `preset` for a compatible local configure preset. Keep machine paths in CMakeUserPresets.json.
- Register tests with CTest. Use any test library. Set `threaded` for host concurrency. A disabled check gives no race evidence.
- Use GCC or Clang with matching sanitizer runtimes. Select compilers with CC and CXX. The diagnostic builds set C and C++ flags in isolated Debug trees. Put essential ABI flags on project targets. Inspect the compilation database for cross-build differences. Do not use a firmware toolchain for host tests.
- clang-tidy uses the nearest policy or the bundled fallback. Formatting covers owned compiled sources with a local style.
- `complexity` is the clang-tidy cognitive complexity threshold. It is not a proof of termination.
- Use matching Clang, llvm-profdata and llvm-cov versions for coverage. Binary paths are relative to the new build tree. Add .exe on Windows. The threshold applies to lines in the selected binaries, not necessarily the entire project.
- For fuzzing, expose a target when CMake variable `C_CPP_FUZZ` is ON. Compile each source of that target with libFuzzer instrumentation. Use a CMake version that records the target object path in the compilation database. Check linked libraries separately. Link the executable with the fuzzer runtime. Use a 1 to 1000000 run limit. The default is 1000. Keep failing inputs from the fuzz directory. To reuse seeds, add a project-relative `corpus` folder under `fuzz`.
- Install Arduino CLI, board cores and libraries separately. Set `ARDUINO_CLI` to an executable path if necessary. The CLI also checks the standard Arduino IDE location on Windows. Both section measurements must exist. Project warnings fail the check. Review external warnings. Limits use bytes in the CLI's text and data sections. Static RAM does not include stack or heap peaks.

Limits: 8 boards, 8 coverage binaries and 512 compiled project entries. Each path or argument can contain 1023 bytes. Each parsed file can contain 32 JSON levels, 32767 tokens, 128 keys per object and 4 MiB. Use the CMake command form with absolute source paths. Invalid evidence fails the check. A tool has 300 seconds per call, or 8 seconds for the inventory.

## Results

Use `--json` for a single report. Each valid run creates a new temporary directory with report.json, per-step logs and isolated build trees. Read a failed step's log before changing code. Logs can include local paths, build arguments and test output. Keep them private. Remove the run directory when you finish.

Exit 0 means all required automated steps passed. Exit 1 means failure or a missing required check. Exit 2 means invocation or configuration error. Doctor is informational. No automated result proves hardware behavior, Power of Ten conformance or MISRA compliance.
