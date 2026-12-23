# Add a part to an existing build with new files only. The next build has its
# command, tests and fuzz mode. The local preset leaves out all board tests.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/parts_sample.cmake")
foreach(required SOURCE_DIR WORK C_COMPILER)
  if("${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/parts-build")
set(root "${base}/source")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}/tmp" "${base}/share")
if(NOT WIN32)
  file(CHMOD "${base}/tmp" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
endif()
cp_parts_copy("${SOURCE_DIR}" "${root}")

# Each configuration makes a private test directory in the temporary directory.
set(test_roots "")
function(cp_step label out_var)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 240)
  foreach(build build local)
    if(EXISTS "${base}/${build}/copperline-test-root.txt")
      file(STRINGS "${base}/${build}/copperline-test-root.txt" lines)
      list(GET lines 0 test_root)
      list(APPEND test_roots "${test_root}")
    endif()
  endforeach()
  set(test_roots "${test_roots}" PARENT_SCOPE)
  if(NOT result EQUAL 0)
    file(REMOVE_RECURSE ${test_roots})
    message(FATAL_ERROR "${label} failed (${result}):\n${out}\n${err}")
  endif()
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

set(options "-DCMAKE_C_COMPILER=${C_COMPILER}" -DCMAKE_BUILD_TYPE=Debug
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF)
cp_step("the first configuration" out
  "${CMAKE_COMMAND}" -S "${root}" -B "${base}/build" -G Ninja ${options})
cp_parts_add_sample("${root}")
# The parts aa_sample, board and zz_sample and main.c share "inspect".
cp_parts_add_command("${root}" aa_sample inspect cp_zz_inspect_run cp_aa_inspect_accepts)
# copperline-fault-cli compiles the sources itself, so it needs the math library
# without copperline_core.
cp_step("the build with the new part" out "${CMAKE_COMMAND}" --build "${base}/build"
  --target copperline copperline-fault-cli copperline-fuzz-parser copperline-zz-sample-tests
  copperline-zz-sample-stub)

# The new tests run in the build. The installed test uses the new command. Each
# test runs two times and fails if its work directory is not empty.
cp_step("the tests of the new part" out "${CMAKE_CTEST_COMMAND}" --test-dir "${base}/build"
  -L "^board$" -R zz_sample --repeat until-fail:2 --no-tests=error --output-on-failure)
foreach(name unit_zz_sample installed_zz_sample)
  if(NOT out MATCHES "${name} [.]+ +Passed")
    message(FATAL_ERROR "${name} did not run:\n${out}")
  endif()
endforeach()
cp_step("the help text" out "${base}/build/copperline${EXE_SUFFIX}" --help)
if(NOT out MATCHES "\n       copperline zz-sample <number>\r?\n       copperline inspect zz-sample \\[--one \\[--two\\]\\]\r?\nRead-only")
  message(FATAL_ERROR "The help text does not have the new command:\n${out}")
endif()

# The first part that accepts the arguments runs. main.c gets the other calls.
foreach(call "aa-sample=aa_sample 3 aa-sample" "zz-sample=zz_sample 3 zz-sample"
    "zz-both=aa_sample 3 zz-both")
  string(REPLACE "=" ";" call "${call}")
  list(GET call 0 word)
  list(GET call 1 expected)
  cp_step("inspect ${word}" out "${base}/build/copperline${EXE_SUFFIX}" inspect ${word})
  string(STRIP "${out}" out)
  if(NOT out STREQUAL expected)
    message(FATAL_ERROR "inspect ${word} gives '${out}', expected '${expected}'.")
  endif()
endforeach()
foreach(call "zz-none.kicad_pcb=missing_board" "zz-none=missing_project")
  string(REPLACE "=" ";" call "${call}")
  list(GET call 0 word)
  list(GET call 1 expected)
  execute_process(COMMAND "${base}/build/copperline${EXE_SUFFIX}" inspect "${base}/${word}"
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
  if(NOT result EQUAL 2 OR NOT "${out}${err}" MATCHES "\"${expected}\"")
    message(FATAL_ERROR "inspect ${word}: exit ${result}, expected ${expected}:\n${out}${err}")
  endif()
endforeach()

# The fuzz program knows the mode, and the replay test runs it with the others.
file(COPY "${SOURCE_DIR}/fixtures/synthetic-kicad/share/kicad/" DESTINATION "${base}/share")
cp_step("the fuzz replay" out "${CMAKE_COMMAND}"
  "-DFUZZ_EXE=${base}/build/copperline-fuzz-parser${EXE_SUFFIX}"
  "-DCORPUS_DIR=${root}/engine/fuzz/corpus" "-DSYNTHETIC_SHARE=${base}/share"
  "-DWORK=${base}" -P "${root}/engine/tests/case_fuzz_replay.cmake")
if(NOT out MATCHES "engine/parts \\([0-9]+ modes: [^)]*zz-sample")
  message(FATAL_ERROR "The fuzz replay does not have the new mode:\n${out}")
endif()

# The local preset registers no board test and says how many it leaves out.
cp_step("the case list" cases "${CMAKE_COMMAND}" -DLIST=cases -P "${root}/.github/checks/parts.cmake")
string(REGEX MATCHALL "[a-z0-9_]+" cases "${cases}")
list(LENGTH cases count)
cp_step("the local preset" out "${CMAKE_COMMAND}" -E chdir "${root}"
  "${CMAKE_COMMAND}" -S "${root}" -B "${base}/local" --preset local ${options})
if(NOT out MATCHES "NOT RUN: ${count} board tests [^\n]*unit_zz_sample")
  message(FATAL_ERROR "The local preset does not report ${count} board tests:\n${out}")
endif()
cp_step("the local test list" out "${CMAKE_CTEST_COMMAND}" --test-dir "${base}/local" -N)
foreach(name IN LISTS cases)
  if(out MATCHES ": ${name}[\r\n]")
    message(FATAL_ERROR "The local preset registers ${name}.")
  endif()
endforeach()
if(NOT out MATCHES ": unit_path_join[\r\n]")
  message(FATAL_ERROR "The local preset does not register the other tests:\n${out}")
endif()

file(REMOVE_RECURSE ${test_roots} "${base}")
message(STATUS "PASS installed_parts_build")
