cmake_policy(SET CMP0054 NEW)
# Copy the files that register and build the engine, and add a synthetic part to
# the copy. The part needs new files only. The copy has only the parts after the
# root, so the time of the tests does not grow with the number of parts. The
# loader names the files of the other parts, which no list has now. They go too.
function(cp_parts_copy source_dir root)
  file(COPY "${source_dir}/CMakeLists.txt" "${source_dir}/CMakePresets.json"
    "${source_dir}/engine" "${source_dir}/profiles" DESTINATION "${root}")
  file(COPY "${source_dir}/.github/checks" DESTINATION "${root}/.github")
  file(GLOB others "${root}/engine/parts/*.cmake" "${root}/engine/coverage/*.json")
  foreach(part IN LISTS ARGN)
    list(FILTER others EXCLUDE REGEX "/${part}[.](cmake|json)$")
  endforeach()
  file(REMOVE ${others})
  # A script can name a file that is only for this script, so repeat the check.
  foreach(round RANGE 5)
    execute_process(COMMAND "${CMAKE_COMMAND}" -DLIST=parts
        -P "${root}/.github/checks/parts.cmake"
      RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    string(REGEX MATCHALL "[a-z0-9_]+" parts "${out}")
    if(result EQUAL 0 AND parts STREQUAL "${ARGN}")
      return()
    endif()
    string(REGEX REPLACE "[ \r\n]+" " " err "${err}")
    if(NOT err MATCHES "\\(unregistered_file\\): [^:]*: (.*)[.] A name after")
      break()
    endif()
    string(REPLACE ", " ";" files "${CMAKE_MATCH_1}")
    list(TRANSFORM files PREPEND "${root}/")
    file(REMOVE_RECURSE ${files})
  endforeach()
  message(FATAL_ERROR "The copy with only the parts (${ARGN}) is not complete: ${result} ${out} ${err}")
endfunction()

function(cp_parts_add_sample root)
  file(WRITE "${root}/engine/parts/zz_sample.cmake" [=[
# A synthetic part.
copperline_part(zz_sample
  SOURCES engine/src/zz_sample.c
  HOSTED .github/checks/zz-sample.sh
  COMMAND zz-sample
    HEADER engine/src/zz_sample.h
    HANDLER cp_zz_sample_run
    USAGE "zz-sample <number>"
  COMMAND inspect
    HEADER engine/src/zz_sample.h
    HANDLER cp_zz_inspect_run
    ACCEPTS cp_zz_inspect_accepts
    USAGE
      "inspect zz-sample [--one [--two]]"
      "inspect zz-more <file> --part REF | --net NAME"
      "inspect zz-more <file> [--all]"
  FUZZ zz-sample
    FILES engine/tests/fuzz_zz_sample.c
    FUNCTION cp_fuzz_zz_sample
  PROGRAM copperline-zz-sample-tests
    FILES engine/tests/test_zz_sample.c
  PROGRAM copperline-zz-sample-stub
    FILES engine/tests/stub_zz_sample.c
  CASE unit_zz_sample
    RUN copperline-zz-sample-tests
    ARGS "@WORK@"
    TIMEOUT 30
  CASE installed_zz_sample
    SCRIPT engine/tests/case_zz_sample.cmake
    DEFINES
      "EXPECTED=zz 7"
      "STUB=$<TARGET_FILE:copperline-zz-sample-stub>"
    TIMEOUT 30
)
]=])
  file(WRITE "${root}/engine/coverage/zz_sample.json" [=[
{
  "schema": "copperline.parts-coverage.v1",
  "files": {
    "engine/src/zz_sample.c": {"line_percent": 80.0, "branch_percent": 60.0}
  }
}
]=])
  file(WRITE "${root}/engine/src/zz_sample.h" [=[
#ifndef COPPERLINE_ZZ_SAMPLE_H
#define COPPERLINE_ZZ_SAMPLE_H
#include <stdbool.h>
#include <stdio.h>
#define CP_ZZ_ARGUMENTS(count) ((count) == 3 ? 1 : 0)
int cp_zz_sample_run(int argc, char **argv, FILE *out);
bool cp_zz_inspect_accepts(int argc, char **argv);
bool cp_aa_inspect_accepts(int argc, char **argv);
int cp_zz_inspect_run(int argc, char **argv, FILE *out);
#endif
]=])
  # The compiler does not know the argument of cbrt(), so each program needs the
  # math library.
  file(WRITE "${root}/engine/src/zz_sample.c" [=[
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "zz_sample.h"
int cp_zz_sample_run(int argc, char **argv, FILE *out)
{
    if (!CP_ZZ_ARGUMENTS(argc)) {
        return 2;
    }
    return fprintf(out, "zz %.0f\n", cbrt(strtod(argv[2], NULL))) < 0 ? 1 : 0;
}
/* Two parts use the same handler, which prints the part that accepted the
 * arguments. Both accept "zz-both", only to show the order. */
static const char *zz_owner = "none";
static bool zz_accepts(int argc, char **argv, const char *word, const char *owner)
{
    zz_owner = owner;
    return argc == 3 && (strcmp(argv[2], word) == 0 || strcmp(argv[2], "zz-both") == 0);
}
bool cp_zz_inspect_accepts(int argc, char **argv)
{
    return zz_accepts(argc, argv, "zz-sample", "zz_sample");
}
bool cp_aa_inspect_accepts(int argc, char **argv)
{
    return zz_accepts(argc, argv, "aa-sample", "aa_sample");
}
int cp_zz_inspect_run(int argc, char **argv, FILE *out)
{
    return fprintf(out, "%s %d %s\n", zz_owner, argc, argv[2]) < 0 ? 1 : 0;
}
]=])
  file(WRITE "${root}/engine/tests/test_zz_sample.c" [=[
#include "zz_sample.h"
/* The mode "wx" fails if the file is there from an earlier run. */
int main(int argc, char **argv)
{
    char path[1024];
    if (argc != 2 || cp_zz_sample_run(1, argv, stdout) != 2
        || snprintf(path, sizeof path, "%s/left-over", argv[1]) >= (int)sizeof path) {
        return 1;
    }
    FILE *file = fopen(path, "wx");
    return file != NULL && fclose(file) == 0 ? 0 : 1;
}
]=])
  file(WRITE "${root}/engine/tests/stub_zz_sample.c" [=[
#include <stdio.h>
#if defined _WIN32 && !defined COPPERLINE_TEST_WINDOWS
#error "A stub needs COPPERLINE_TEST_WINDOWS on Windows"
#endif
int main(void)
{
    return puts("stub") < 0 ? 1 : 0;
}
]=])
  file(WRITE "${root}/engine/tests/fuzz_zz_sample.c" [=[
#include "parts_fuzz.h"
CpPartsFuzz cp_fuzz_zz_sample;
int cp_fuzz_zz_sample(const CpFuzzInput *input, unsigned *sink)
{
    *sink ^= (unsigned)input->len;
    return input->data[input->len] == '\0' && input->capacity > input->len ? 0 : 1;
}
]=])
  file(WRITE "${root}/engine/tests/case_zz_sample.cmake" [=[
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CLI}" zz-sample 343 OUTPUT_VARIABLE out RESULT_VARIABLE result)
string(STRIP "${out}" out)
if(NOT result EQUAL 0 OR NOT out STREQUAL "${EXPECTED}")
  message(FATAL_ERROR "zz-sample: ${result} ${out}")
endif()
execute_process(COMMAND "${STUB}" OUTPUT_VARIABLE out RESULT_VARIABLE result)
if(NOT result EQUAL 0 OR NOT out MATCHES "^stub")
  message(FATAL_ERROR "The stub: ${result} ${out}")
endif()
# The directory is empty and only for this case, also in the second run.
file(GLOB found "${WORK}/*")
if(NOT "${found}" STREQUAL "" OR NOT WORK MATCHES "/installed_zz_sample$")
  message(FATAL_ERROR "The work directory ${WORK} is not empty: ${found}")
endif()
file(WRITE "${WORK}/left-over" "")
]=])
  file(WRITE "${root}/engine/fuzz/corpus/zz-sample/one.txt" "one\n")
  file(WRITE "${root}/.github/checks/zz-sample.sh" "exit 0\n")
endfunction()

# Add a part that has only one command. It shares the header and the handlers of
# the synthetic part. An empty ACCEPTS leaves out the field.
function(cp_parts_add_command root part command handler accepts)
  if(accepts)
    set(accepts "\n    ACCEPTS ${accepts}")
  endif()
  file(WRITE "${root}/engine/parts/${part}.cmake" "copperline_part(${part}
  COMMAND ${command}
    HEADER engine/src/zz_sample.h
    HANDLER ${handler}${accepts}
    USAGE \"${command} ${part}\"
)
")
endfunction()

# Give one entry of an llvm-cov export. All its measurements have this result.
function(cp_parts_coverage_entry out_var source percent functions)
  set(measure "\"count\":10,\"percent\":${percent}")
  set(${out_var} "{\"filename\":\"/repo/${source}\",\"summary\":{\"functions\":${functions},\"lines\":{${measure}},\"branches\":{${measure}}}}" PARENT_SCOPE)
endfunction()
