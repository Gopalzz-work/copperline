# The common part of the cases of the build files: case_cmake_config.cmake,
# case_cmake_multi.cmake, case_cmake_roots.cmake and case_cmake_programs.cmake. One
# case for all of them was the longest test on each computer (up to 236 seconds, run
# 51890938850), and it could not use more than one place of CTest.
cmake_policy(SET CMP0054 NEW)
include("${MODULE}")
include("${SOURCE_DIR}/engine/cmake/CopperlineTestRoot.cmake")
include("${SOURCE_DIR}/engine/tests/nested_build.cmake")

set(work "${WORK}/cmake-config")
file(REMOVE_RECURSE "${work}")
file(MAKE_DIRECTORY "${work}")
find_program(NINJA_EXE ninja)
if(NOT NINJA_EXE)
  message(FATAL_ERROR "the cases of the build files require ninja")
endif()

# On Windows, the temporary directory can have a short name, such as RUNNER~1,
# and CMake can store the long name. Upper and lower case are the same there.
function(cp_path_text out_var text)
  string(REPLACE "\\" "/" text "${text}")
  if(WIN32)
    string(TOLOWER "${text}" text)
  endif()
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

# The two forms of the path of a build: that of this case and that of CMake.
function(cp_build_forms build out_var)
  file(STRINGS "${build}/CMakeCache.txt" stored
    REGEX "^CMAKE_CACHEFILE_DIR:INTERNAL=")
  string(REGEX REPLACE "^[^=]*=" "" stored "${stored}")
  if(stored STREQUAL "")
    message(FATAL_ERROR "The cache does not have its directory: ${build}")
  endif()
  cp_path_text(given "${build}")
  cp_path_text(stored "${stored}")
  set(${out_var} "${given}" "${stored}" PARENT_SCOPE)
endfunction()

function(cp_run command)
  execute_process(COMMAND ${command}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Command failed (${result}): ${command}\n${output}\n${error}")
  endif()
endfunction()

function(cp_run_expect_fail label)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(result EQUAL 0)
    message(FATAL_ERROR "${label}: command unexpectedly succeeded\n${output}\n${error}")
  endif()
endfunction()

function(cp_read_root build_dir out_var)
  if(NOT EXISTS "${build_dir}/copperline-test-root.txt")
    message(FATAL_ERROR "Missing test root description in ${build_dir}")
  endif()
  file(STRINGS "${build_dir}/copperline-test-root.txt" lines)
  list(GET lines 0 root)
  list(GET lines 2 cli)
  set(${out_var} "${root}" PARENT_SCOPE)
  set(${out_var}_CLI "${cli}" PARENT_SCOPE)
endfunction()

function(cp_remove_root root)
  if(IS_DIRECTORY "${root}")
    if(EXISTS "${root}/.copperline-test-marker")
      file(REMOVE_RECURSE "${root}")
    else()
      message(FATAL_ERROR "Refusing to remove directory without marker: ${root}")
    endif()
  endif()
endfunction()

function(cp_hash path out_var)
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "Missing executable: ${path}")
  endif()
  file(SHA256 "${path}" digest)
  set(${out_var} "${digest}" PARENT_SCOPE)
endfunction()
