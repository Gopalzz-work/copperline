# The design rules check (DRC) of the real KiCad for a routed board (#66). REAL_KICAD_CLI is the program,
# and base is the directory of the test. Its directory "home" must exist.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)

# The errors that a new track or via can cause. The other types are about the drawing.
set(errors shorting_items tracks_crossing clearance hole_clearance hole_to_hole holes_co_located
  copper_edge_clearance track_width via_diameter annular_width drill_out_of_range items_not_allowed
  connection_width net_conflict)

# Set result to one line for each error, and open to the text of the missing connections.
function(check_with_kicad label board)
  cp_run("${base}" out err status "${CMAKE_COMMAND}" -E env "HOME=${base}/home"
    "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home" "LC_ALL=C"
    "${REAL_KICAD_CLI}" pcb drc --refill-zones --all-track-errors --severity-all --format json
    -o "${board}.json" "${board}")
  cp_assert_eq("${status}" "0" "${label}: KiCad (${out}${err})")
  file(READ "${board}.json" text)
  string(JSON count LENGTH "${text}" violations)
  set(lines "")
  set(index 0)
  while(index LESS count)
    string(JSON type GET "${text}" violations ${index} type)
    if(type IN_LIST errors)
      string(JSON items GET "${text}" violations ${index} items)
      string(REGEX MATCHALL "\"uuid\"[^\"]*\"[^\"]*\"" names "${items}")
      list(SORT names)
      string(MD5 name "${type} ${names}")
      list(APPEND lines "${type} ${name}")
    endif()
    math(EXPR index "${index}+1")
  endwhile()
  string(JSON open GET "${text}" unconnected_items)
  set(result "${lines}" PARENT_SCOPE)
  set(open "${open}" PARENT_SCOPE)
endfunction()
