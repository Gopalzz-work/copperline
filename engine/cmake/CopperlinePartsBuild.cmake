# Add the parts of engine/parts to the targets and tests of CMakeLists.txt.
include("${CMAKE_CURRENT_LIST_DIR}/CopperlineParts.cmake")

option(COPPERLINE_BOARD_PARTS "Build and test engine/parts" ON)
set(_cp_generated "${CMAKE_CURRENT_BINARY_DIR}/generated")
list(LENGTH CP_PARTS _cp_part_count)
message(STATUS "Copperline parts: ${_cp_part_count} (${CP_PARTS})")

# Only the preset of the local verifier uses OFF. The loader above has checked
# the part files also in that case. parts.sh compares the numbers in this message.
if(NOT COPPERLINE_BOARD_PARTS)
  set(_cp_left_out ${CP_PART_CASES_POSIX})
  if(WIN32)
    set(_cp_left_out ${CP_PART_CASES_WINDOWS})
  endif()
  list(LENGTH CP_PART_SOURCES _cp_source_count)
  list(LENGTH _cp_left_out _cp_case_count)
  list(LENGTH CP_PART_FUZZ_MODES _cp_mode_count)
  list(JOIN _cp_left_out " " _cp_left_out)
  message(STATUS "Board parts NOT BUILT and NOT TESTED: ${_cp_source_count} sources, ${_cp_case_count} tests, ${_cp_mode_count} fuzz modes (COPPERLINE_BOARD_PARTS=OFF): ${_cp_left_out}")
  foreach(_cp_list SOURCES CONFIGURES PROGRAMS CASES FUZZ_MODES COMMANDS TOOLS)
    set(CP_PART_${_cp_list} "")
  endforeach()
endif()

foreach(_cp_file IN LISTS CP_PART_CONFIGURES)
  include("${CMAKE_CURRENT_SOURCE_DIR}/${_cp_file}")
endforeach()

# main.c calls cp_parts_run() before its own commands. Each command has one small
# function with direct calls. It calls the function of the next command if it does
# not accept the arguments, so the functions stay short for any number of commands.
# Parts that share a command name are tried in the order of the part files.
set(_cp_headers "")
set(_cp_functions "")
set(_cp_next cp_parts_run_none)
set(_cp_usage "")
set(_cp_recovery "")
set(_cp_named "")
foreach(_cp_key IN LISTS CP_PART_COMMANDS)
  get_filename_component(_cp_name "${_cp_key}" NAME)
  get_filename_component(_cp_header "${CP_COMMAND_${_cp_key}_HEADER}" NAME)
  list(APPEND _cp_headers "#include \"${_cp_header}\"\n")
  foreach(_cp_line IN LISTS CP_COMMAND_${_cp_key}_USAGE)
    string(APPEND _cp_usage "    \"       copperline ${_cp_line}\\n\",\n")
    # The usage error of main.c names its own commands. It must also name each
    # new one, one time and without the options. All leading words are the
    # command, so "inspect view" is new when main.c has only "inspect".
    string(REGEX MATCH "^[a-z][a-z0-9_-]*( [a-z][a-z0-9_-]*)*" _cp_words "${_cp_line}")
    if(NOT _cp_words IN_LIST _cp_named
       AND NOT CP_SHARED_MAIN MATCHES "copperline ${_cp_words}[^a-z0-9_-]")
      list(APPEND _cp_named "${_cp_words}")
      string(REGEX REPLACE " [[|-].*" "" _cp_line "${_cp_line}")
      string(APPEND _cp_recovery " \\\n    \" | ${_cp_line}\"")
    endif()
  endforeach()
endforeach()
# C needs a function before its first call, so the last command comes first.
list(LENGTH CP_PART_COMMANDS _cp_number)
set(_cp_keys ${CP_PART_COMMANDS})
list(REVERSE _cp_keys)
foreach(_cp_key IN LISTS _cp_keys)
  get_filename_component(_cp_name "${_cp_key}" NAME)
  set(_cp_condition "!cp_text_is(argv[1], \"${_cp_name}\")")
  if(CP_COMMAND_${_cp_key}_ACCEPTS)
    string(APPEND _cp_condition
      "\n        || !${CP_COMMAND_${_cp_key}_ACCEPTS}(argc, argv)")
  endif()
  string(APPEND _cp_functions
"/* ${_cp_key} */
static bool cp_parts_run_${_cp_number}(int argc, char **argv, FILE *out, int *status)
{
    if (${_cp_condition}) {
        return ${_cp_next}(argc, argv, out, status);
    }
    *status = ${CP_COMMAND_${_cp_key}_HANDLER}(argc, argv, out);
    return true;
}

")
  set(_cp_next "cp_parts_run_${_cp_number}")
  math(EXPR _cp_number "${_cp_number} - 1")
endforeach()
list(REMOVE_DUPLICATES _cp_headers)
list(JOIN _cp_headers "" _cp_headers)
file(CONFIGURE OUTPUT "${_cp_generated}/copperline_parts_commands.h" @ONLY CONTENT
"/* Generated from engine/parts by CopperlinePartsBuild.cmake. */
#ifndef COPPERLINE_PARTS_COMMANDS_H
#define COPPERLINE_PARTS_COMMANDS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include \"text.h\"
@_cp_headers@
/* The help lines end with NULL. */
static const char *const cp_parts_usage[] = {
@_cp_usage@    NULL
};

/* The commands that main.c does not have, for its usage error. */
#define CP_PARTS_RECOVERY \"\"@_cp_recovery@

/* No part accepts the arguments, so main.c handles them. */
static bool cp_parts_run_none(int argc, char **argv, FILE *out, int *status)
{
    (void)argc;
    (void)argv;
    (void)out;
    (void)status;
    return false;
}

@_cp_functions@/* Run the first command that accepts the arguments. Return false if no part
 * accepts them. */
static bool cp_parts_run(int argc, char **argv, FILE *out, int *status)
{
    if (argc < 2) {
        return false;
    }
    return @_cp_next@(argc, argv, out, status);
}

#endif
")
target_include_directories(copperline PRIVATE engine/src "${_cp_generated}")

# The MCP server offers the tools of the parts after its own tools. A build
# without tools has only its own.
set(_cp_headers "")
set(_cp_rows "")
foreach(_cp_name IN LISTS CP_PART_TOOLS)
  get_filename_component(_cp_header "${CP_TOOL_${_cp_name}_HEADER}" NAME)
  list(APPEND _cp_headers "#include \"${_cp_header}\"\n")
  string(APPEND _cp_rows "    &${CP_TOOL_${_cp_name}_DATA},\n")
endforeach()
list(REMOVE_DUPLICATES _cp_headers)
list(JOIN _cp_headers "" _cp_headers)
set(_cp_extension "NULL")
set(_cp_header "")
if(CP_PART_TOOLS)
  set(_cp_extension "(&cp_tool_extension)")
  set(_cp_header "#include \"tool_server.h\"\n")
endif()
file(CONFIGURE OUTPUT "${_cp_generated}/copperline_parts_tools.h" @ONLY CONTENT
"/* Generated from engine/parts by CopperlinePartsBuild.cmake. */
#ifndef COPPERLINE_PARTS_TOOLS_H
#define COPPERLINE_PARTS_TOOLS_H

#include \"tool.h\"
@_cp_headers@
/* The table ends with NULL. */
static const CpTool *const cp_parts_tools[] = {
@_cp_rows@    NULL
};

#endif
")
file(CONFIGURE OUTPUT "${_cp_generated}/copperline_parts_mcp.h" @ONLY CONTENT
"/* Generated from engine/parts by CopperlinePartsBuild.cmake. */
#ifndef COPPERLINE_PARTS_MCP_H
#define COPPERLINE_PARTS_MCP_H

#include <stddef.h>
@_cp_header@
/* The CpMcpExtension that offers the tools of the parts, or NULL. */
#define CP_PARTS_MCP @_cp_extension@

#endif
")
target_include_directories(copperline_core PRIVATE "${_cp_generated}")

list(TRANSFORM CP_PART_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/"
  OUTPUT_VARIABLE _cp_absolute)
target_sources(copperline_core PRIVATE ${_cp_absolute})
# As in CMakeLists.txt and with its pattern, the fault program compiles only the
# sources with a fault hook again.
if(BUILD_TESTING)
  foreach(_cp_source IN LISTS _cp_absolute)
    file(STRINGS "${_cp_source}" _cp_fault_hook
      LIMIT_COUNT 1 REGEX "${_cp_fault_hooks}")
    if(_cp_fault_hook)
      target_sources(copperline-fault-cli PRIVATE "${_cp_source}")
    endif()
  endforeach()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_cp_absolute})
  # This program compiles main.c with another build profile. That directory stays
  # the first one.
  target_include_directories(copperline-upgrade-cli PRIVATE "${_cp_generated}")
endif()

# Engine sources can call functions of the math library. Some test programs
# compile engine sources and do not use copperline_core.
if(UNIX)
  get_property(_cp_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
  foreach(_cp_target IN LISTS _cp_targets)
    get_target_property(_cp_type ${_cp_target} TYPE)
    if(_cp_type STREQUAL "EXECUTABLE")
      target_link_libraries(${_cp_target} PRIVATE m)
    endif()
  endforeach()
endif()

if(NOT BUILD_TESTING)
  return()
endif()

# The fuzz program calls the function of a part for the modes that it does not
# know. A shared test runs all modes that this build has.
set(_cp_prototypes "")
set(_cp_rows "")
foreach(_cp_name IN LISTS CP_PART_FUZZ_MODES)
  set(_cp_function "${CP_FUZZ_${_cp_name}_FUNCTION}")
  string(APPEND _cp_prototypes "CpPartsFuzz ${_cp_function};\n")
  string(APPEND _cp_rows "    {\"${_cp_name}\", ${_cp_function}},\n")
  list(TRANSFORM CP_FUZZ_${_cp_name}_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/"
    OUTPUT_VARIABLE _cp_absolute)
  target_sources(copperline-fuzz-parser PRIVATE ${_cp_absolute})
endforeach()
file(CONFIGURE OUTPUT "${_cp_generated}/copperline_parts_fuzz.h" @ONLY CONTENT
"/* Generated from engine/parts by CopperlinePartsBuild.cmake. */
#ifndef COPPERLINE_PARTS_FUZZ_H
#define COPPERLINE_PARTS_FUZZ_H

#include \"parts_fuzz.h\"

@_cp_prototypes@
/* The table ends with an empty entry. */
static const CpPartsFuzzMode cp_parts_fuzz_modes[] = {
@_cp_rows@    {NULL, NULL}
};

#endif
")
target_include_directories(copperline-fuzz-parser PRIVATE
  engine/tests "${_cp_generated}")

set_property(TEST fuzz_replay APPEND PROPERTY ENVIRONMENT
  "COPPERLINE_BOARD_PARTS=$<BOOL:${COPPERLINE_BOARD_PARTS}>")

# A program can be a stub that the engine starts, so it gets the platform
# definitions of copperline-kicad-stub.
set(_cp_platform_definition _XOPEN_SOURCE=700)
if(WIN32)
  set(_cp_platform_definition COPPERLINE_TEST_WINDOWS=1)
elseif(APPLE)
  set(_cp_platform_definition _DARWIN_C_SOURCE)
endif()
foreach(_cp_name IN LISTS CP_PART_PROGRAMS)
  add_executable(${_cp_name} ${CP_PROGRAM_${_cp_name}_FILES})
  if(_cp_name MATCHES "-stub$")
    copperline_stub_profile(${_cp_name})
  endif()
  # A program with this end has the test faults of the platform.
  if(_cp_name MATCHES "-fault-tests$")
    target_sources(${_cp_name} PRIVATE "${COPPERLINE_PLATFORM_SOURCE}")
    target_compile_definitions(${_cp_name} PRIVATE COPPERLINE_TEST_FAULTS=1)
    set_target_properties(${_cp_name} PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
    if(MSVC)
      target_compile_definitions(${_cp_name} PRIVATE COPPERLINE_COMPILER_MSVC=1)
    endif()
  endif()
  target_link_libraries(${_cp_name} PRIVATE copperline_core)
  target_include_directories(${_cp_name} PRIVATE engine/src)
  target_compile_definitions(${_cp_name} PRIVATE ${_cp_platform_definition})
  set_target_properties(${_cp_name} PROPERTIES
    C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
endforeach()

# Replace @NAME@ with the value of the build variable. An unknown name is an
# error, because a test with an empty value can pass without a check. The pattern
# has all characters that string(CONFIGURE) accepts. A name with other characters
# than A-Z, 0-9 and _ or a name that CMake sets itself is not a build variable.
function(copperline_part_expand out_var case)
  set(result "")
  foreach(value IN LISTS ARGN)
    string(REGEX MATCHALL "@[A-Za-z0-9/_.+-]+@" names "${value}")
    foreach(name IN LISTS names)
      string(REPLACE "@" "" name "${name}")
      if(NOT name MATCHES "^[A-Z][A-Z0-9_]+$" OR name MATCHES "^(ARG|CMAKE_MATCH_)"
         OR "${${name}}" STREQUAL "")
        cp_part_fail("unknown_variable" "Case '${case}' uses @${name}@, but the build has no such value.")
      endif()
    endforeach()
    string(CONFIGURE "${value}" value @ONLY)
    list(APPEND result "${value}")
  endforeach()
  set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

set(SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(_cp_runner "${CMAKE_CURRENT_LIST_DIR}/CopperlinePartsCase.cmake")
foreach(_cp_name IN LISTS CP_PART_CASES)
  set(_cp_real "${CP_CASE_${_cp_name}_REAL_KICAD}")
  set(_cp_platform "${CP_CASE_${_cp_name}_PLATFORM}")
  if((_cp_real AND NOT _cp_real_kicad) OR (WIN32 AND _cp_platform STREQUAL "posix")
     OR (NOT WIN32 AND _cp_platform STREQUAL "windows"))
    continue()
  endif()
  # CopperlinePartsCase.cmake empties this directory at the start of the case.
  set(WORK "${COPPERLINE_TEST_WORK}/parts/${_cp_name}")
  copperline_part_expand(_cp_args "${_cp_name}" ${CP_CASE_${_cp_name}_ARGS})
  copperline_part_expand(_cp_defines "${_cp_name}" ${CP_CASE_${_cp_name}_DEFINES})
  list(TRANSFORM _cp_defines PREPEND "-D")
  set(_cp_script "${CP_CASE_${_cp_name}_SCRIPT}")
  if(CP_CASE_${_cp_name}_RUN)
    add_test(NAME ${_cp_name}
      COMMAND ${CMAKE_COMMAND} "-DPART_WORK=${WORK}" -P "${_cp_runner}"
        -- $<TARGET_FILE:${CP_CASE_${_cp_name}_RUN}> ${_cp_args})
  elseif(_cp_real)
    add_test(NAME ${_cp_name}
      COMMAND ${CMAKE_COMMAND}
        "-DCLI=${COPPERLINE_INSTALLED_CLI}"
        "-DEXE_SUFFIX=${CMAKE_EXECUTABLE_SUFFIX}"
        "-DFIXTURES=${CMAKE_SOURCE_DIR}/fixtures"
        "-DPART_WORK=${WORK}"
        "-DPART_SCRIPT=${CMAKE_SOURCE_DIR}/${_cp_script}"
        "-DSCRIPTS=${CMAKE_SOURCE_DIR}/engine/tests"
        "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
        "-DREAL_KICAD_CLI=${COPPERLINE_KICAD_CLI}"
        "-DREAL_KICAD_SHARE=${COPPERLINE_KICAD_SHARE}"
        "-DREAL_KICAD_COMMIT=${COPPERLINE_KICAD_COMMIT}"
        ${_cp_defines}
        -P "${_cp_runner}")
  else()
    copperline_add_installed_case(${_cp_name} ../cmake/CopperlinePartsCase.cmake
      "-DPART_WORK=${WORK}"
      "-DPART_SCRIPT=${CMAKE_SOURCE_DIR}/${_cp_script}"
      "-DC_COMPILER=${CMAKE_C_COMPILER}" ${_cp_defines})
  endif()
  set(_cp_labels production installed mandatory board)
  if(_cp_name MATCHES "^unit_")
    set(_cp_labels production unit mandatory board)
  endif()
  list(APPEND _cp_labels "part-${CP_CASE_${_cp_name}_PART}")
  if(_cp_real)
    list(APPEND _cp_labels real-kicad)
  endif()
  set_tests_properties(${_cp_name} PROPERTIES
    FIXTURES_REQUIRED installed_cli
    TIMEOUT ${CP_CASE_${_cp_name}_TIMEOUT} LABELS "${_cp_labels}")
  # KiCad programs share one lock file in the temporary directory. Each case has
  # its own directory (test_helpers.cmake), so cases can run at the same time. A
  # case uses the places of two tests, so that KiCad has a processor. CTest starts
  # it when two places are free, thus usually after the shorter tests. In the hosted
  # run 51683569045, the longest of these cases needed 34 of its 120 seconds.
  if(_cp_real)
    set_tests_properties(${_cp_name} PROPERTIES PROCESSORS 2)
  endif()
endforeach()
