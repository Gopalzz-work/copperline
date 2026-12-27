# Print one list of engine/parts, one entry on each line. The shell checks and
# the workflow read their entries from here. Incomplete data gives an error.
# Usage:
#   cmake -DLIST=<list> [-DROOT=<repository>] -P .github/checks/parts.cmake
# Lists: parts, sources, programs, cases, synthetic-cases, fuzz-modes, commands
# (as <part>/<command>), tools and hosted. The case lists are for the platform of this host.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
if(DEFINED ROOT)
  get_filename_component(CP_PARTS_ROOT "${ROOT}" ABSOLUTE)
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../engine/cmake/CopperlineParts.cmake")

set(platform POSIX)
set(synthetic POSIX_SYNTHETIC)
if(WIN32)
  set(platform WINDOWS)
  set(synthetic WINDOWS)
endif()
set(list_parts CP_PARTS)
set(list_sources CP_PART_SOURCES)
set(list_programs CP_PART_PROGRAMS)
set(list_cases CP_PART_CASES_${platform})
set(list_synthetic-cases CP_PART_CASES_${synthetic})
set(list_fuzz-modes CP_PART_FUZZ_MODES)
set(list_commands CP_PART_COMMANDS)
set(list_tools CP_PART_TOOLS)
set(list_hosted CP_PART_HOSTED)
if(NOT DEFINED LIST OR NOT DEFINED list_${LIST})
  message(FATAL_ERROR "LIST must be parts, sources, programs, cases, synthetic-cases, fuzz-modes, commands, tools or hosted.")
endif()
set(entries "${${list_${LIST}}}")
if(NOT entries STREQUAL "")
  list(JOIN entries "\n" entries)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${entries}")
endif()
