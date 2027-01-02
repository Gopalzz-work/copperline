# The options of a build that a case makes, and the proof that its time does not
# increase with the sources of the engine. See engine/cmake/CopperlineTestCore.cmake.
cmake_policy(SET CMP0011 NEW)
cmake_policy(SET CMP0054 NEW)
foreach(required OUTER_BUILD OUTER_CORE OUTER_COMPILER)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

# The local verifier leaves out engine/parts, so a build of its cases does this too. The
# directory of the board formats is only in a build with engine/parts.
file(STRINGS "${OUTER_BUILD}/CMakeCache.txt" nested_options
  REGEX "^COPPERLINE_BOARD_(PARTS:BOOL=[A-Za-z0-9]+|FORMATS_DIR:[A-Z]+=.+)$")
if(NOT "${nested_options}" MATCHES "(^|;)COPPERLINE_BOARD_PARTS:")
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

# A build that compiles the engine again has hundreds of these objects. A build with two
# configurations has main.c two times, and each source that reads the KiCad build profile
# four times: in the library and in the program.
function(cp_expect_few_objects build)
  set(limit 0)
  if(nested_core)
    file(STRINGS "${OUTER_BUILD}/copperline-core-facts.txt" sources REGEX "^SOURCES=")
    string(REGEX REPLACE "^SOURCES=" "" sources "${sources}")
    string(REPLACE "\\;" ";" sources "${sources}")
    set(readers "")
    foreach(source IN LISTS sources)
      get_filename_component(source "${source}" ABSOLUTE BASE_DIR "${SOURCE_DIR}")
      file(STRINGS "${source}" found REGEX "copperline_build_profile[.]h" LIMIT_COUNT 1)
      if(found)
        list(APPEND readers "${source}")
      endif()
    endforeach()
    list(LENGTH readers limit)
    math(EXPR limit "4 * ${limit} + 2")
  endif()
  file(GLOB_RECURSE objects "${build}/CMakeFiles/copperline_core.dir/*.o"
    "${build}/CMakeFiles/copperline_core.dir/*.obj"
    "${build}/CMakeFiles/copperline.dir/*.o"
    "${build}/CMakeFiles/copperline.dir/*.obj")
  list(LENGTH objects count)
  if(count EQUAL 0 OR (nested_core AND count GREATER limit))
    message(FATAL_ERROR "The build compiles ${count} sources of the engine, and at most ${limit} are necessary: main.c and the sources that read the KiCad build profile (${readers}). Build: ${build}")
  endif()
  message(STATUS "The build compiled ${count} sources of the engine: ${build}")
endfunction()
