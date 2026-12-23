cmake_policy(SET CMP0054 NEW)
# Copy the files that register and build the engine, and add a synthetic part to
# the copy. The part needs new files only.
function(cp_parts_copy source_dir root)
  file(COPY "${source_dir}/CMakeLists.txt" "${source_dir}/CMakePresets.json"
    "${source_dir}/engine" "${source_dir}/profiles" DESTINATION "${root}")
  file(COPY "${source_dir}/.github/checks" DESTINATION "${root}/.github")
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
  FUZZ zz-sample
    FILES engine/tests/fuzz_zz_sample.c
    FUNCTION cp_fuzz_zz_sample
  PROGRAM copperline-zz-sample-tests
    FILES engine/tests/test_zz_sample.c
  CASE unit_zz_sample
    RUN copperline-zz-sample-tests
    ARGS "@SOURCE_DIR@"
    TIMEOUT 30
  CASE installed_zz_sample
    SCRIPT engine/tests/case_zz_sample.cmake
    DEFINES "EXPECTED=zz 7"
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
#include <stdio.h>
int cp_zz_sample_run(int argc, char **argv, FILE *out);
#endif
]=])
  # The compiler does not know the argument of cbrt(), so each program needs the
  # math library.
  file(WRITE "${root}/engine/src/zz_sample.c" [=[
#include <math.h>
#include <stdlib.h>
#include "zz_sample.h"
int cp_zz_sample_run(int argc, char **argv, FILE *out)
{
    if (argc != 3) {
        return 2;
    }
    return fprintf(out, "zz %.0f\n", cbrt(strtod(argv[2], NULL))) < 0 ? 1 : 0;
}
]=])
  file(WRITE "${root}/engine/tests/test_zz_sample.c" [=[
#include "zz_sample.h"
int main(int argc, char **argv)
{
    return argc == 2 && cp_zz_sample_run(1, argv, stdout) == 2 ? 0 : 1;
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
]=])
  file(WRITE "${root}/engine/fuzz/corpus/zz-sample/one.txt" "one\n")
  file(WRITE "${root}/.github/checks/zz-sample.sh" "exit 0\n")
endfunction()
