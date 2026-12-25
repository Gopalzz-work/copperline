# Board parts

A board ticket adds files and edits no shared list. The file `engine/parts/<prefix>.cmake` registers them. This is a complete example for the prefix `geom`:

```cmake
# Distance and area of copper (#58).
copperline_part(geom
  SOURCES engine/src/geom.c engine/src/geom_area.c
  HOSTED .github/checks/geom-demos.sh
  COMMAND measure
    HEADER engine/src/geom_cli.h
    HANDLER cp_geom_cli_run
    USAGE "measure <board.kicad_pcb>"
  TOOL measure_board
    HEADER engine/src/geom_cli.h
    DATA cp_tool_measure_board
  FUZZ geom
    FILES engine/tests/fuzz_geom.c
    FUNCTION cp_fuzz_geom
  PROGRAM copperline-geom-tests
    FILES engine/tests/test_geom.c
  CASE unit_geom
    RUN copperline-geom-tests
    ARGS "@SOURCE_DIR@/fixtures/boards" "@WORK@"
    TIMEOUT 60
  CASE installed_geom
    SCRIPT engine/tests/case_geom.cmake
    TIMEOUT 60
  CASE installed_geom_real_kicad
    SCRIPT engine/tests/case_geom_real_kicad.cmake
    REAL_KICAD
    TIMEOUT 240
)
```

- All records are optional. A value is one word or one string. It cannot be empty and cannot have a semicolon or a backslash. Only `USAGE` can have brackets, in pairs.
- A `CASE` can also have `PLATFORM posix` or `windows`, and a script case can have `DEFINES "NAME=value"`. `CONFIGURE` names a CMake file in `engine/cmake` that the build includes.
- `@SOURCE_DIR@`, `@WORK@` and other build variables work in `ARGS` and `DEFINES`. The file has no other variables.
- `@WORK@`, and `WORK` in a script, is the work directory of one case. It is empty at the start of each run, and no other case uses it. At the end of a `ctest` run, `production_cleanup` deletes all of them. To keep the files, add `-FC installed_cli` to `ctest`. The first line of `build/geom/copperline-test-root.txt` is the test directory, and the files are in its `work/parts/<case>`.
- Each `PROGRAM` links `copperline_core`. On Windows it has `COPPERLINE_TEST_WINDOWS=1`. For a stub that the engine starts, add `PROGRAM copperline-geom-stub` with its `FILES`, and give the case `DEFINES "GEOM_STUB=$<TARGET_FILE:copperline-geom-stub>"`. The script then uses `${GEOM_STUB}`. A program with a name that ends with `-fault-tests` has the platform with its test faults (`COPPERLINE_TEST_FAULTS`).
- A handler is `int name(int argc, char **argv, FILE *out)`. `argv[1]` is the command, but `argc` can be 2, so the handler checks the arguments. It writes to `out`, flushes it, and returns 1 if a write fails. The other results are the [exit codes](../architecture.md) of the engine. All handler, `ACCEPTS` and fuzz functions start with `cp_`, and all programs start with `copperline-`.
- Parts can share a command, such as `inspect`, with `main.c` and with other parts. Each of them then needs `ACCEPTS` with a `bool name(int argc, char **argv)`. This function must accept only the words of its own ticket, for example `argv[2]` is `view`, so that the order of the parts never matters. `main.c` gets the calls that no part accepts. See `engine/parts/board.cmake`.
- The help text shows each `USAGE` line. If `main.c` does not have the command, its usage error also names it one time, without the options. The command is all leading words in small letters, such as `inspect view`. Write one line for each command, not `check board|sheet`. The first argument starts with `<`, `[` or `-`. A line such as `check 3d <file>` or `check BOARD <file>` stops the build. `main.c` needs no edit.
- A `TOOL` offers one command to agents through the MCP server. `DATA` is the name of a `const CpTool` that the header declares. See [Tools for agents](#tools-for-agents).
- A fuzz function has the type `CpPartsFuzz` from `engine/tests/parts_fuzz.h`. Its saved inputs are in `engine/fuzz/corpus/<mode>/`.
- Script cases get `CLI`, `FAULT_CLI`, `FIXTURES`, `WORK`, `SCRIPTS`, `SOURCE_DIR` and `C_COMPILER`. Real KiCad cases get `CLI`, `REAL_KICAD_CLI`, `REAL_KICAD_SHARE` and the four paths. `DEFINES` cannot replace these names.
- No other test runs at the same time as a real KiCad case, so keep these cases short.
- Keep a case below 10 seconds without KiCad. Every case gets the labels `board` and `part-<prefix>`.
- A part cannot register `engine/src/platform/*.c`. If a ticket needs a platform change, ask the owner of the branch.
- A type, constant or macro has one name in all headers of `engine/src`, because a program can include each of them. `engine-static.sh` compiles all headers together.
- A header needs no registration. It has only declarations, types and macros. Put each function in a `.c` file, also a `static inline` function, because a header cannot have a coverage threshold.
- A static object of more than 16 MiB must be a member of the union in `engine/src/command_storage.h`, so that all commands share the space. A ticket can add its member there. The build without parts compiles that header too, so include only headers. `installed_image_size` fails if the program needs 1,280 MiB.
- A function can use at most 16,384 bytes of the stack, and a call path less than 32,768. `CpBoardInfo` alone has more than 19,000 bytes, so make it, `CpBoardResult` and `CpError` objects of a command `static`. Set such an object at the start of each call. `engine-static.sh` measures this with `stack-use.sh`, which you can also run alone.
- A `.c` file in `engine/src` or `engine/tests`, a `case_*.cmake` script or a corpus directory that nothing registers stops the build. A script that a registered script reads with `include` counts as registered.
- The tests of the first release are in `CMakeLists.txt`. A test file there can have a name from a variable. It then counts as registered if its case is in `engine/tests/required_cases.cmake`: `installed_x` or `unit_x` for `case_x.cmake`, and `unit_x` for `test_x.c`. This is not possible for a case that `CMakeLists.txt` registers with its complete name, or for a second file of one case. The check of the results fails if such a case does not run. Do not add a board case to that file.

Add these files too:

- `engine/coverage/geom.json` with a `line_percent` and a `branch_percent` for each source. Copy the form of `board.json`. Measure with `engine-coverage.sh`, and set each threshold 1 to 3 points below the result. Each source needs at least one branch, such as an `if`, in a program that the check measures. Without it, the check stops with `zero_measurement`. So put a table alone, such as the refusals of a command, into a file with functions: a file that has only data has no measurement, and no threshold can be correct for it.
- `docs/changes/geom.md` with the changelog text, links to the documents and the manual C review.
- `docs/agents/regression-properties/geom.md` with one row for each corrected defect.

## Tools for agents

The MCP server offers the tools of all parts after its own eleven tools, sorted by name. It calls the function of the command, so an agent and the command line get the same report. No list needs an edit. Two parts cannot have a tool with the same name. A build without parts has no such tools.

1. Write the command with the function `int name(int argc, char **argv, CpSink *out)`. Let the handler for `FILE` make a sink with `cp_sink_file` and call this function. `engine/src/guide_cli.c` is the smallest example, and `obligation_cli.c` has options and pages.
2. Give the table of refusals of the command in `CpBoardResult.table`. Each reason of an error has a rule with the check, the object, the measured value and the limit. Write the complete error with `cp_board_report_heading`. An error without a rule says `internal`: that is a defect. Set `CpRefusalFacts` to the object and the value of this call, and name the next step in `recovery`.
3. Describe the tool with `CpTool` from `engine/src/tool.h`: the parameters with their options, and each member of the report. The server makes the input and output schema from this. A parameter for a file must have the kind `CP_TOOL_PATH`, because the server then checks that the file is below its root.
4. Give long lists in pages with `cp_board_json_page_open`, `_take` and `_close`. A reply without a limit from the caller has at most 3,000 bytes, and each reply has at most 16,000 bytes. A longer reply gives the reason `reply_too_large`.
5. Call `cp_platform_interrupted` in each loop that can need more than a few milliseconds, and stop if it is true. This is how the server answers other messages, gives a run ID after two seconds, and stops a run. The function must set each static object again, because the server calls it many times.
6. Set `slow` if the work always needs more than two seconds. Set `writes` if the command makes a file, and name the tool in the instructions in `engine/src/tool_server.c`. `unit_tool` compares the two. A tool must not approve, waive or replace a file.
7. Keep large objects off the stack. The path from the server into the command must stay below the limits in `docs/requirements.md`. Tools that check the stack do not follow the call through the pointer. The server needs about 9,700 bytes up to that call, so the command can use about 20,000 bytes.
8. Add the tool to `docs/agent-guide.md`, and one call for it to `case_tool_session.cmake`. That case compares the command line with both protocol revisions and fails if the guide does not name a tool.

Test only this part:

```sh
cmake -S . -B build/geom -G Ninja -DCOPPERLINE_REAL_KICAD_TESTS=OFF
cmake --build build/geom
ctest --test-dir build/geom -L '^part-geom$' --no-tests=error --output-on-failure
cmake -DLIST=cases -P .github/checks/parts.cmake
```

`c-cpp local` checks the part files, but it does not build or test any part, because it reads at most 512 compile entries and stops the tests at 300 seconds. On 23 December 2026 the build has 573 entries with all parts and 390 without them. So the preset `local` sets `COPPERLINE_BOARD_PARTS=OFF`. It also does not run the `CONFIGURE` files. Its build log says `NOT BUILT and NOT TESTED`. `verify.sh production` and each hosted job with the production tests build and test all parts. Other jobs, such as `portable` and `engine-qualify.sh`, do not test them. To run all board tests, also those with KiCad 10.0.9, use a separate build:

```sh
cmake -S . -B build/parts-kicad -G Ninja -DCOPPERLINE_REAL_KICAD_TESTS=ON -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build/parts-kicad
bash .github/checks/parts.sh run build/parts-kicad
```

A ticket never edits these files: `CMakeLists.txt`, `CMakePresets.json`, `engine/src/main.c`, `engine/tests/required_cases.cmake`, `owned_sources.cmake`, `fuzz_parsers.c`, `case_fuzz_replay.cmake`, `engine/coverage-baseline.json`, the part and coverage files of another ticket, `.github/checks/*` except its own new script, `.github/workflows/`, `CHANGELOG.md`, `docs/README.md`, `docs/manual-review-c11.md` and `docs/agents/regression-properties.md`. If a ticket needs a change there, ask the owner of the branch.
