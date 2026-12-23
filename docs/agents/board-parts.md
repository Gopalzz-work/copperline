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

- All records are optional. A `CASE` can also have `PLATFORM posix` or `windows`, and a script case can have `DEFINES "NAME=value"`. `CONFIGURE` names a CMake file in `engine/cmake` that the build includes.
- `@SOURCE_DIR@`, `@WORK@` and other build variables work in `ARGS` and `DEFINES`. The file has no other variables.
- `@WORK@`, and `WORK` in a script, is the work directory of one case. It is empty at the start of each run, and no other case uses it. Its files stay after the run.
- Each `PROGRAM` links `copperline_core`. On Windows it has `COPPERLINE_TEST_WINDOWS=1`. For a stub that the engine starts, add `PROGRAM copperline-geom-stub` with its `FILES`, and give the case `DEFINES "GEOM_STUB=$<TARGET_FILE:copperline-geom-stub>"`. The script then uses `${GEOM_STUB}`.
- A handler is `int name(int argc, char **argv, FILE *out)`.
- Parts can share a command, such as `inspect`, with `main.c` and with other parts. Each of them then needs `ACCEPTS` with a `bool name(int argc, char **argv)`. This function must accept only the words of its own ticket, for example `argv[2]` is `view`, so that the order of the parts never matters. `main.c` gets the calls that no part accepts. See `engine/parts/board.cmake`.
- A fuzz function has the type `CpPartsFuzz` from `engine/tests/parts_fuzz.h`. Its saved inputs are in `engine/fuzz/corpus/<mode>/`.
- Script cases get `CLI`, `FAULT_CLI`, `FIXTURES`, `WORK`, `SCRIPTS`, `SOURCE_DIR` and `C_COMPILER`. Real KiCad cases get `CLI`, `REAL_KICAD_CLI`, `REAL_KICAD_SHARE` and the four paths.
- Keep a case below 10 seconds without KiCad. Every case gets the label `board`.
- A header-only change needs no registration. A `.c` file, test script or corpus directory that nothing registers stops the build.

Add these files too:

- `engine/coverage/geom.json` with a `line_percent` and a `branch_percent` for each source. Copy the form of `board.json`. Measure with `engine-coverage.sh`, and set each threshold 1 to 3 points below the result.
- `docs/changes/geom.md` with the changelog text, links to the documents and the manual C review.
- `docs/agents/regression-properties/geom.md` with one row for each corrected defect.

Test only this part:

```sh
cmake -S . -B build/geom -G Ninja -DCOPPERLINE_REAL_KICAD_TESTS=OFF
cmake --build build/geom
ctest --test-dir build/geom -R geom --no-tests=error --output-on-failure
cmake -DLIST=cases -P .github/checks/parts.cmake
```

`c-cpp local` leaves out all board tests and its build log says `NOT RUN`. `.github/checks/parts.sh run build/geom` runs all of them and needs a build with KiCad.

A ticket never edits these files: `CMakeLists.txt`, `CMakePresets.json`, `engine/src/main.c`, `engine/tests/required_cases.cmake`, `owned_sources.cmake`, `fuzz_parsers.c`, `case_fuzz_replay.cmake`, `engine/coverage-baseline.json`, the part and coverage files of another ticket, `.github/checks/*` except its own new script, `.github/workflows/`, `CHANGELOG.md`, `docs/README.md`, `docs/manual-review-c11.md` and `docs/agents/regression-properties.md`. If a ticket needs a change there, ask the owner of the branch.
