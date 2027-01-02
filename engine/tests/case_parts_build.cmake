# Add a part to an existing build with new files only. The next build has its
# command, tests and fuzz mode. The local preset leaves out all board parts.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/parts_sample.cmake")
foreach(required SOURCE_DIR WORK C_COMPILER)
  if("${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
# The sources of this test have a new path, so ccache never has an object for them. It
# only cost 11 to 13 seconds in the Release jobs on Linux.
set(ENV{CCACHE_DISABLE} 1)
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
macro(cp_collect_roots)
  foreach(build build local)
    if(EXISTS "${base}/${build}/copperline-test-root.txt")
      file(STRINGS "${base}/${build}/copperline-test-root.txt" lines)
      list(GET lines 0 test_root)
      list(APPEND test_roots "${test_root}")
    endif()
  endforeach()
endmacro()
function(cp_step label out_var)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 240)
  cp_collect_roots()
  set(test_roots "${test_roots}" PARENT_SCOPE)
  if(NOT result EQUAL 0)
    file(REMOVE_RECURSE ${test_roots})
    message(FATAL_ERROR "${label} failed (${result}):\n${out}\n${err}")
  endif()
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

set(options "-DCMAKE_C_COMPILER=${C_COMPILER}" -DCMAKE_BUILD_TYPE=Debug
  -DCOPPERLINE_REAL_KICAD_TESTS=OFF -DCMAKE_EXPORT_COMPILE_COMMANDS=ON)
# The first configuration has no part.
cp_step("the first configuration" out
  "${CMAKE_COMMAND}" -S "${root}" -B "${base}/build" -G Ninja ${options})
cp_parts_add_sample("${root}")
# A name between two @ that is not a build variable stops the configuration. The
# last three are names inside the function that replaces them.
file(READ "${root}/engine/parts/zz_sample.cmake" part_text)
foreach(name "nope" "NOPE2" "no-pe/x.y+1" "value" "ARGN" "CMAKE_MATCH_0")
  string(REPLACE "ARGS \"@WORK@\"" "ARGS \"x@${name}@\" \"--help\"" changed "${part_text}")
  file(WRITE "${root}/engine/parts/zz_sample.cmake" "${changed}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp"
      "${CMAKE_COMMAND}" -S "${root}" -B "${base}/build"
    RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE err)
  cp_collect_roots()
  if(result EQUAL 0 OR NOT err MATCHES "\\(unknown_variable\\)")
    file(REMOVE_RECURSE ${test_roots})
    message(FATAL_ERROR "@${name}@ gives exit ${result} and not unknown_variable:\n${err}")
  endif()
endforeach()
file(WRITE "${root}/engine/parts/zz_sample.cmake" "${part_text}")
# The parts aa_sample and zz_sample and main.c share "inspect".
cp_parts_add_command("${root}" aa_sample inspect cp_zz_inspect_run cp_aa_inspect_accepts)
# copperline-fault-cli compiles the sources itself, so it needs the math library
# without copperline_core.
cp_step("the build with the new part" out "${CMAKE_COMMAND}" --build "${base}/build"
  --target copperline copperline-fault-cli copperline-fuzz-parser copperline-zz-sample-tests
  copperline-zz-sample-stub)

# Count the compile entries of a source, or of all sources.
function(cp_entries out_var build source)
  file(READ "${base}/${build}/compile_commands.json" commands)
  string(REGEX MATCHALL "\"file\": \"[^\"]*${source}\"" commands "${commands}")
  list(LENGTH commands count)
  set(${out_var} "${count}" PARENT_SCOPE)
endfunction()
# The fault program compiles a part source again only if it has a fault hook. A
# new hook starts a new configuration. Each name of the pattern in CMakeLists.txt
# is a hook without the others. The compile database does not have the
# entries of the fault program, so look for its object.
set(fault_object "${base}/build/CMakeFiles/copperline-fault-cli.dir/engine/src/zz_sample.c.*")
cp_entries(count build "/engine/src/zz_sample[.]c")
file(GLOB found "${fault_object}")
if(NOT count EQUAL 1 OR found)
  message(FATAL_ERROR "Without a fault hook: ${count} compile entries of zz_sample.c, and '${found}'.")
endif()
file(READ "${root}/engine/src/zz_sample.c" sample_text)
foreach(hook COPPERLINE_TEST_FAULTS CP_UPGRADE_STOP)
  file(GLOB found "${fault_object}")
  if(found)
    file(REMOVE ${found})
  endif()
  file(WRITE "${root}/engine/src/zz_sample.c" "${sample_text}#ifdef ${hook}\n#endif\n")
  cp_step("the build with a fault hook" out "${CMAKE_COMMAND}" --build "${base}/build"
    --target copperline copperline-fault-cli copperline-zz-sample-tests)
  cp_entries(count build "/engine/src/zz_sample[.]c")
  file(GLOB found "${fault_object}")
  if(NOT count EQUAL 1 OR NOT found)
    message(FATAL_ERROR "With ${hook}: ${count} compile entries of zz_sample.c, and '${found}'.")
  endif()
endforeach()

# The installed test names programs of the first release too. A new CTest does not
# start a test if a program in its command is missing, so build all of them. The
# list is from the generated tests.
file(STRINGS "${base}/build/CTestTestfile.cmake" lines REGEX "^add_test.*zz_sample")
string(REGEX MATCHALL "/parts-build/build/[^/\"]*copperline-[^/\"]*\"" lines "${lines}")
set(programs "")
foreach(line IN LISTS lines)
  string(REGEX REPLACE "^.*/|\"$" "" line "${line}")
  list(APPEND programs "${line}")
endforeach()
list(REMOVE_DUPLICATES programs)
foreach(name copperline-kicad-stub copperline-zz-sample-tests copperline-zz-sample-stub)
  if(NOT "${name}${EXE_SUFFIX}" IN_LIST programs)
    message(FATAL_ERROR "The new tests do not name ${name}: ${programs}")
  endif()
endforeach()
cp_step("the programs of the new tests" out "${CMAKE_COMMAND}" --build "${base}/build"
  --target ${programs})
foreach(name IN LISTS programs)
  if(NOT EXISTS "${base}/build/${name}")
    message(FATAL_ERROR "A new test needs ${name}, and the build did not make it:\n${out}")
  endif()
endforeach()

# The new tests run in the build. The installed test uses the new command. Each
# test runs two times and fails if its work directory is not empty.
cp_step("the tests of the new part" out "${CMAKE_CTEST_COMMAND}" --test-dir "${base}/build"
  -L "^part-zz_sample$" --repeat until-fail:2 --no-tests=error --output-on-failure)
foreach(name unit_zz_sample installed_zz_sample)
  if(NOT out MATCHES "${name} [.]+ +Passed")
    message(FATAL_ERROR "${name} did not run:\n${out}")
  endif()
endforeach()
cp_step("the help text" out "${base}/build/copperline${EXE_SUFFIX}" --help)
if(NOT out MATCHES "\n       copperline zz-sample <number>\r?\n       copperline inspect zz-sample \\[--one \\[--two\\]\\]\r?\n       copperline inspect zz-more <file> --part REF [|] --net NAME\r?\n       copperline inspect zz-more <file> \\[--all\\]\r?\nRead-only")
  message(FATAL_ERROR "The help text does not have the new command:\n${out}")
endif()
# The usage error of main.c names each new command one time, without the options.
# "inspect" is not new, but its new subcommands are.
execute_process(COMMAND "${base}/build/copperline${EXE_SUFFIX}" zz-unknown
  RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
string(JSON recovery ERROR_VARIABLE err GET "${out}" error recovery)
if(NOT result EQUAL 2
   OR NOT recovery MATCHES " [|] mcp --root <dir> [|] (.* [|] )?zz-sample <number> [|] inspect zz-sample [|] inspect zz-more <file>[.] Options: --help[.]$"
   OR recovery MATCHES "[|] inspect <board"
   OR recovery MATCHES "inspect zz-more.*inspect zz-more")
  message(FATAL_ERROR "The usage error (exit ${result}) is not complete:\n${out}")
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
foreach(call "zz-none=missing_project")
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

# Measure the new source with llvm-cov. It expands a macro of its header in a
# function, so llvm-cov lists the header, and the coverage gate accepts it. This
# needs Clang and llvm-cov of one version, which the coverage job always has.
find_program(llvm_cov llvm-cov)
find_program(llvm_profdata llvm-profdata)
set(versions "")
foreach(tool "${C_COMPILER}" "${llvm_cov}")
  set(out "")
  if(tool)
    execute_process(COMMAND "${tool}" --version OUTPUT_VARIABLE out ERROR_QUIET)
  endif()
  if(NOT out MATCHES "Apple" AND out MATCHES "(clang|LLVM) version ([0-9]+)")
    list(APPEND versions "${CMAKE_MATCH_2}")
  endif()
endforeach()
list(LENGTH versions tools)
list(REMOVE_DUPLICATES versions)
list(LENGTH versions different)
if(tools EQUAL 2 AND different EQUAL 1 AND llvm_profdata AND NOT WIN32)
  cp_step("the measured program" out "${C_COMPILER}" -std=c11 -fprofile-instr-generate
    -fcoverage-mapping -I "${root}/engine/src" "${root}/engine/src/zz_sample.c"
    "${root}/engine/tests/test_zz_sample.c" -o "${base}/measured" -lm)
  cp_step("the measurement" out "${CMAKE_COMMAND}" -E env
    "LLVM_PROFILE_FILE=${base}/measured.profraw" "${base}/measured" "${base}")
  cp_step("the profile" out "${llvm_profdata}" merge "${base}/measured.profraw"
    -o "${base}/measured.profdata")
  cp_step("the coverage export" export "${llvm_cov}" export -summary-only
    "-instr-profile=${base}/measured.profdata" "${base}/measured")
  string(JSON count LENGTH "${export}" data 0 files)
  math(EXPR last "${count} - 1")
  set(entries "")
  foreach(index RANGE ${last})
    string(JSON entry GET "${export}" data 0 files ${index})
    string(JSON name GET "${entry}" filename)
    if(name MATCHES "/zz_sample[.]h$")
      list(APPEND entries "${entry}")
    endif()
  endforeach()
  list(LENGTH entries count)
  if(NOT count EQUAL 1)
    message(FATAL_ERROR "llvm-cov does not list zz_sample.h:\n${export}")
  endif()
  cp_step("the source list" sources "${CMAKE_COMMAND}" -DLIST=sources
    -P "${root}/.github/checks/parts.cmake")
  string(REGEX MATCHALL "[^\r\n]+" sources "${sources}")
  foreach(source IN LISTS sources)
    cp_parts_coverage_entry(entry "${source}" 100.0 "{\"count\":1}")
    list(APPEND entries "${entry}")
  endforeach()
  list(JOIN entries "," entries)
  file(WRITE "${base}/coverage.json" "{\"data\":[{\"files\":[${entries}]}]}")
  cp_step("the coverage gate" out "${CMAKE_COMMAND}" "-DCOVERAGE_JSON=${base}/coverage.json"
    "-DRESULT=${base}/gate.json" "-DFILTER=${base}/filter.txt"
    -P "${root}/.github/checks/parts-coverage-gate.cmake")
  if(NOT out MATCHES "left out[^\n]*: engine/src/zz_sample[.]h")
    message(FATAL_ERROR "The coverage gate does not name zz_sample.h:\n${out}")
  endif()
  message(STATUS "Measured a header with llvm-cov ${versions}.")
elseif(DEFINED ENV{LLVM_PROFILE_FILE})
  message(FATAL_ERROR "The coverage run needs Clang and llvm-cov of one version: ${versions}")
else()
  message(STATUS "NOT MEASURED: a header with llvm-cov. The coverage job does this.")
endif()

# The local preset builds and tests no part and says what it leaves out. A wrong
# part file stops it too.
cp_step("the case list" cases "${CMAKE_COMMAND}" -DLIST=cases -P "${root}/.github/checks/parts.cmake")
string(REGEX MATCHALL "[a-z0-9_]+" cases "${cases}")
set(local "${CMAKE_COMMAND}" -E chdir "${root}"
  "${CMAKE_COMMAND}" -S "${root}" -B "${base}/local" --preset local ${options})
file(WRITE "${root}/engine/parts/zz_sample.cmake" "copperline_part(zz_sample\n  SOURCE x)\n")
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/tmp" ${local}
  RESULT_VARIABLE result OUTPUT_QUIET ERROR_VARIABLE err)
cp_collect_roots()
if(result EQUAL 0 OR NOT err MATCHES "\\(unknown_field\\)")
  file(REMOVE_RECURSE ${test_roots})
  message(FATAL_ERROR "The local preset accepts a wrong part file (${result}):\n${err}")
endif()
file(WRITE "${root}/engine/parts/zz_sample.cmake" "${part_text}")
cp_step("the local preset" out ${local})
if(NOT out MATCHES "Board parts NOT BUILT and NOT TESTED: 1 sources, 2 tests, 1 fuzz modes [^\n]*unit_zz_sample")
  message(FATAL_ERROR "The local preset does not report the parts:\n${out}")
endif()
cp_entries(count local "/zz_sample[.]c")
if(NOT count EQUAL 0)
  message(FATAL_ERROR "The local preset compiles ${count} files of a part.")
endif()
# The verifier has a limit for the compile entries and gives no reason for more. The
# number does not depend on the parts, so it is the number of the repository.
cp_entries(count local "")
file(STRINGS "${SOURCE_DIR}/.agents/skills/c-cpp-project/tools/src/verify.h" limit
  REGEX "[ ,]SOURCES = [0-9]+")
if(NOT limit MATCHES "[ ,]SOURCES = ([0-9]+)")
  message(FATAL_ERROR "verify.h does not have the limit for the compile entries.")
endif()
set(limit "${CMAKE_MATCH_1}")
math(EXPR reserve "${limit} - ${count}")
if(count LESS 100 OR reserve LESS 0)
  message(FATAL_ERROR "The local preset has ${count} compile entries. The bundled verifier accepts at most ${limit}.")
endif()
message(STATUS "The local preset has ${count} compile entries of ${limit}, reserve ${reserve}.")
# This build has no command of a part. The first build changes to the local preset, so
# only the sources that the parts change are compiled again. Before, this compiled the
# complete engine a second time. Both directories must have the same compile commands and
# the same generated headers. A header that is only in the changed directory is deleted, so
# a source that reads it does not compile, as in a new directory.
file(READ "${base}/local/compile_commands.json" fresh_commands)
cp_step("the change to the local preset" out "${CMAKE_COMMAND}" -E chdir "${root}"
  "${CMAKE_COMMAND}" -S "${root}" -B "${base}/build" --preset local ${options})
file(READ "${base}/build/compile_commands.json" commands)
foreach(list fresh_commands commands)
  string(REPLACE "\\\\" "/" ${list} "${${list}}")
  string(REPLACE "\\" "/" ${list} "${${list}}")
endforeach()
string(REPLACE "/parts-build/build" "/parts-build/local" commands "${commands}")
if(NOT commands STREQUAL fresh_commands)
  message(FATAL_ERROR "The build that changed to the local preset has other compile commands than a new one.")
endif()
foreach(tree IN ITEMS local build)
  file(GLOB_RECURSE headers_${tree} RELATIVE "${base}/${tree}" "${base}/${tree}/generated/*")
endforeach()
if(NOT headers_local)
  message(FATAL_ERROR "The local preset has no generated header.")
endif()
foreach(header IN LISTS headers_build)
  if(NOT header IN_LIST headers_local)
    message(STATUS "Only a build with the parts has ${header}.")
    file(REMOVE "${base}/build/${header}")
  endif()
endforeach()
foreach(header IN LISTS headers_local)
  set(hash_build "no file")
  file(SHA256 "${base}/local/${header}" hash_local)
  if(EXISTS "${base}/build/${header}")
    file(SHA256 "${base}/build/${header}" hash_build)
  endif()
  if(NOT hash_build STREQUAL hash_local)
    message(FATAL_ERROR "The build that changed to the local preset has another ${header} than a new one.")
  endif()
endforeach()
cp_step("the local build" out "${CMAKE_COMMAND}" --build "${base}/build" --target copperline)
if(NOT out MATCHES "main[.]c")
  message(FATAL_ERROR "The change to the local preset did not compile main.c again:\n${out}")
endif()
cp_step("the local help text" out "${base}/build/copperline${EXE_SUFFIX}" --help)
if(out MATCHES "zz-")
  message(FATAL_ERROR "The local preset has a command of a part:\n${out}")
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
