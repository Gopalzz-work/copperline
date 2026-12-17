# Local C and C++ checks

Use project commands first. For the [github-hosted profile](verification.md), run section 1 locally. Run diagnostics on hosted runners. Keep the two results separate. Substitute actual paths for the quoted shell variables below. Keep build directories separate for each target, compiler and sanitizer. Use only trusted build definitions.

## 1. Compile and test without instrumentation

Build the real target with its own compiler, dialect, defines and headers. Run the narrowest test first, then the required suite. Test empty, maximum and one-past-limit inputs, invalid data and dependency failures. Record test counts. A run with no tests proves nothing.

For GCC and Clang, start with `-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Wformat=2 -Werror` on project code. Add `-Wstrict-prototypes` for C. Use `/W4 /WX` for MSVC and `/permissive-` where supported for C++. Check additional warnings for the actual compiler. These sets do not enable every warning. Report vendor diagnostics separately. Do not weaken project settings or edit dependencies to hide warnings.

## 2. Run clang-tidy

1. Use the matching `compile_commands.json`. For CMake with Ninja or Makefiles, a separate configure with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` can produce it. Preserve the project toolchain. Check that the database has the source, language and target options. Build generated headers first.
2. Set `build` to the database directory and `source` to a translation unit. Use the nearest project policy automatically:

   ```sh
   clang-tidy -p "$build" "$source"
   ```

   Only if no project policy exists, resolve `profile` to [clang-tidy.yaml](clang-tidy.yaml) beside this guide:

   ```sh
   clang-tidy --config-file="$profile" --verify-config
   clang-tidy --config-file="$profile" -p "$build" "$source"
   ```

3. Repeat for affected translation units. For a header change, include its C and C++ consumers where applicable. Use a project-specific `--header-filter` for owned headers. Check a standalone file only with its complete compiler arguments after `--`. Do not accept guessed flags, parser errors or skipped files as a pass.
4. Treat a failed configuration check as a coverage gap. Report unsupported checks and the installed version. Review diagnostics before edits. Do not run bulk fixes or add blanket suppressions.

Read [diagnostic limits](diagnostics.md) when interpreting findings. The fallback checks analyzer findings, bug patterns, selected CERT and C++ rules, recursion, function length and discarded results. Manually inspect bounds, hidden allocations, indirect calls, assertion quality and hardware behavior. Run the project's MISRA analyzer and manual checks separately. Record the edition, tool version, configuration, exclusions, findings and deviation references.

## 3. Run sanitizers for host checks only

Use dedicated **test** configurations. Instrument the code under test as well as the test driver. Pass the sanitizer selection at compile time and at final link through the compiler driver. Use debug symbols and frame pointers. For Clang or GCC, add these flags to separate builds:

| Host build | Compile and link flags | Workload |
| --- | --- | --- |
| ASan + UBSan | `-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all` | Run the host suite, including boundary and failure paths. |
| TSan | `-O1 -g -fno-omit-frame-pointer -fsanitize=thread` | Run concurrent tests repeatedly, including contention and shutdown. |

Never combine TSan with ASan. Use a separate TSan run for shared-state or threaded code. For a single-threaded host without a concurrency model, mark TSan N/A and explain why. A host race check cannot establish MCU interrupt safety.

- On Windows, use `/fsanitize=address` with a supported MSVC test configuration. This covers ASan only. For portable code, use a supported Linux or WSL toolchain for missing checks. Label those results as Linux, not native Windows.
- Run the binaries. Inspect output and exit status. Fail on any sanitizer diagnostic, even if the process exits successfully. Report unavailable runtimes or unexercised paths. A successful link alone is not a pass.
- Keep sanitizer flags, libraries and binaries out of normal builds, packages and firmware. Do not change global flags or release presets. Check normal compile and link commands for instrumentation before delivery.

## 4. Compile Arduino firmware without upload

Use the project's build command. For Arduino CLI, set `cli` to the executable, `fqbn` to the project's board with options, `sketch` to the sketch directory and `board_build` to a fresh build directory. If the CLI is absent from PATH, check the installed Arduino IDE under `resources/app/lib/backend/resources`.

```sh
"$cli" core list
"$cli" compile --fqbn "$fqbn" --warnings all --build-path "$board_build" "$sketch"
```

Repeat for each supported board in scope. Record core version, flash and static RAM use, warnings and remaining limits. Static RAM totals exclude peak stack and heap use. Never upload, reset a device or install a core without permission.

Use the generated database if compatible. If necessary, request `--only-compilation-database` in a separate directory. This does **not** compile firmware. Analyze the generated `.ino.cpp` rather than raw `.ino`. If Clang cannot model the target flags, ABI or headers, report target analysis as SKIPPED. Analyze and sanitize the portable logic on the host. Do not remove target flags and claim board coverage.

## 5. Record evidence

For each check, report target, command or preset, result, counts and gaps. Separate normal builds, clang-tidy, ASan, UBSan, TSan, MISRA review, Power of Ten review, board compilation and hardware tests. Use PASS, FAIL, SKIPPED or N/A. Include the reason for every gap. A missing required check blocks readiness.

For tool options, use `clang-tidy --help`, `clang --help` and `arduino-cli compile --help` locally. See [offline.md](offline.md) for additional evidence sources.
