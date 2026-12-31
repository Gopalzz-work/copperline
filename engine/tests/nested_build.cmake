# The options of a build that a case makes, and the proof that its time does not
# increase with the sources of the engine. See engine/cmake/CopperlineTestCore.cmake.
cmake_policy(SET CMP0054 NEW)
foreach(required OUTER_BUILD OUTER_CORE OUTER_COMPILER)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

# The local verifier leaves out engine/parts, so a build of its cases does this too.
file(STRINGS "${OUTER_BUILD}/CMakeCache.txt" nested_options
  REGEX "^COPPERLINE_BOARD_PARTS:BOOL=[A-Za-z0-9]+$")
list(LENGTH nested_options nested_count)
if(NOT nested_count EQUAL 1)
  message(FATAL_ERROR "The build has no value for COPPERLINE_BOARD_PARTS: ${OUTER_BUILD}")
endif()
list(TRANSFORM nested_options PREPEND "-D")
set(nested_core FALSE)
if(EXISTS "${OUTER_BUILD}/copperline-core-facts.txt")
  set(nested_core TRUE)
  list(APPEND nested_options "-DCMAKE_C_COMPILER=${OUTER_COMPILER}"
    "-DCOPPERLINE_TEST_CORE=${OUTER_CORE}"
    "-DCOPPERLINE_TEST_CORE_FACTS=${OUTER_BUILD}/copperline-core-facts.txt")
endif()

# A build that compiles the engine again has hundreds of these objects.
function(cp_expect_few_objects build)
  file(GLOB_RECURSE objects "${build}/CMakeFiles/copperline_core.dir/*.o"
    "${build}/CMakeFiles/copperline_core.dir/*.obj"
    "${build}/CMakeFiles/copperline.dir/*.o"
    "${build}/CMakeFiles/copperline.dir/*.obj")
  list(LENGTH objects count)
  if(count EQUAL 0 OR (nested_core AND count GREATER 12))
    message(FATAL_ERROR "The build compiles ${count} sources of the engine: ${build}")
  endif()
  message(STATUS "The build compiled ${count} sources of the engine: ${build}")
endfunction()
