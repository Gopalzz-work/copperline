# Compare one saved KiCad project with a hand-written connectivity list.
# The automatic tests and the manual editor check use this same command:
#   cmake -DPROJECT=<root .kicad_sch> -DEXPECTED=<list> -DKICAD_CLI=<path>
#         -DNETLIST=<new file outside the project> [-DCHANGES=R1=2k,R2=2k]
#         -P engine/tests/check_connectivity.cmake
# It exits nonzero for a lost or added connection dot, net, pin or value.
# -DJUNCTIONS_ONLY=ON checks the connection dots without KiCad.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/connectivity_helpers.cmake")

foreach(name PROJECT EXPECTED)
  if(NOT DEFINED ${name} OR "${${name}}" STREQUAL "")
    message(FATAL_ERROR "${name} is required")
  endif()
endforeach()
get_filename_component(PROJECT "${PROJECT}" ABSOLUTE)
get_filename_component(project_dir "${PROJECT}" DIRECTORY)
cp_read_expected("${EXPECTED}" "${CHANGES}" expected)
if(JUNCTIONS_ONLY)
  list(FILTER expected INCLUDE REGEX "^junction[|]")
endif()

set(sheets "")
foreach(line IN LISTS expected)
  if(line MATCHES "^junction[|]([^|]+)[|]")
    list(APPEND sheets "${CMAKE_MATCH_1}")
  endif()
endforeach()
list(REMOVE_DUPLICATES sheets)
set(actual "")
foreach(sheet IN LISTS sheets)
  cp_read_junctions("${project_dir}" "${sheet}" junctions)
  list(APPEND actual ${junctions})
endforeach()

if(NOT JUNCTIONS_ONLY)
  foreach(name KICAD_CLI NETLIST)
    if(NOT DEFINED ${name} OR "${${name}}" STREQUAL "")
      message(FATAL_ERROR "${name} is required")
    endif()
  endforeach()
  file(REMOVE "${NETLIST}")
  execute_process(COMMAND "${KICAD_CLI}" sch export netlist
      --format kicadsexpr -o "${NETLIST}" "${PROJECT}"
    RESULT_VARIABLE export_result OUTPUT_VARIABLE export_output
    ERROR_VARIABLE export_error TIMEOUT 60)
  if(NOT export_result EQUAL 0)
    message(FATAL_ERROR
      "netlist_failed: ${export_result}\n${export_output}${export_error}")
  endif()
  cp_read_netlist("${NETLIST}" netlist)
  list(APPEND actual ${netlist})
endif()

cp_compare_connectivity("${expected}" "${actual}" "${PROJECT}")
list(LENGTH expected count)
message(STATUS "PASS connectivity: ${count} matching lines in ${PROJECT}")
