# The local router on boards, compared with the design rules check (DRC) of the real KiCad (#66).
# The boards are from a generator that shares no code with Copperline. They have removed copper,
# zones, areas and more than one net class. After the route, KiCad fills the zones again. A net that
# the router calls complete has no missing connection then, and the board has no new error.
# The small boards are from three independent reviews, except two (curve-error and arc-circle). On each of them, one rule decides:
# the hole of a new via beside a drawing, the clearance of a pad when vias are narrow, holes of blind vias
# that end above the track, and lines on the layer Margin. Then a drawing on the hole of a via with unused
# copper, curves on copper and on the edge, the same curve in a project with a large error for curves, and
# an arc with equal ends, which is a circle. The last one is a round board with a flat side, and pins with
# unused copper near it.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake" NO_POLICY_SCOPE)
set(CP_RUN_TIMEOUT 60)
foreach(required REAL_KICAD_CLI ROUTER)
  if(NOT DEFINED ${required} OR NOT EXISTS "${${required}}")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(boards "${SCRIPTS}/route_boards")
set(base "${WORK}/route")
cp_make_empty("${base}")
cp_make_empty("${base}/home")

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

# Set problems to the new errors, and to the complete nets with a missing connection.
function(compare label board before complete)
  check_with_kicad("${label}" "${board}")
  set(problems "")
  foreach(line IN LISTS result)
    if(NOT line IN_LIST before)
      list(APPEND problems "${line}")
    endif()
  endforeach()
  foreach(net IN LISTS complete)
    string(FIND "${open}" "[${net}]" at)
    if(NOT at EQUAL -1)
      list(APPEND problems "open ${net}")
    endif()
  endforeach()
  set(problems "${problems}" PARENT_SCOPE)
endfunction()

# Route the board, and compare it with KiCad.
function(route_board name nets)
  set(before "${base}/${name}-before.kicad_pcb")
  set(after "${base}/${name}-after.kicad_pcb")
  configure_file("${boards}/${name}.kicad_pcb" "${before}" COPYONLY)
  foreach(stage before after fault)
    configure_file("${boards}/${name}.kicad_pro" "${base}/${name}-${stage}.kicad_pro" COPYONLY)
  endforeach()
  file(STRINGS "${boards}/${name}.args" words)
  cp_run("${base}" out err status "${ROUTER}" file "${before}" "${after}" ${words})
  cp_assert_eq("${status}" "0" "${name}: the router (${out}${err})")
  string(REGEX MATCHALL "answer [^ ]+ state 1" answers "${out}")
  set(complete "")
  foreach(answer IN LISTS answers)
    string(REGEX REPLACE "answer ([^ ]+) state 1" "\\1" net "${answer}")
    list(APPEND complete "${net}")
  endforeach()
  list(LENGTH complete count)
  cp_assert_eq("${count}" "${nets}" "${name}: the complete nets (${out})")
  check_with_kicad("${name} before the route" "${before}")
  set(old "${result}")
  compare("${name}" "${after}" "${old}" "${complete}")
  cp_assert_eq("${problems}" "" "${name}: KiCad agrees")
  set(old "${old}" PARENT_SCOPE)
  set(complete "${complete}" PARENT_SCOPE)
endfunction()

function(check_board name nets)
  set(after "${base}/${name}-after.kicad_pcb")
  set(fault "${base}/${name}-fault.kicad_pcb")
  route_board(${name} ${nets})

  # The comparison finds a missing track, and a new track that is much too wide.
  file(READ "${after}" text)
  string(FIND "${text}" "(segment" from REVERSE)
  string(LENGTH "${text}" length)
  math(EXPR rest "${length}-${from}")
  string(SUBSTRING "${text}" 0 ${from} start)
  string(SUBSTRING "${text}" ${from} ${rest} end)
  string(REGEX REPLACE "^\\(segment[^\n]*\n([\t ]+[^\n]*\n)*[\t ]*\\)" "" end "${end}")
  cp_write_text("${fault}" "${start}${end}")
  compare("${name} without a track" "${fault}" "${old}" "${complete}")
  cp_assert_match("${problems}" "^open " "${name}: the comparison finds a missing track")
  string(SUBSTRING "${text}" ${from} ${rest} end)
  string(REGEX REPLACE "^(\\(segment[^w]*\\(width )[0-9.]+" "\\1 4" end "${end}")
  cp_write_text("${fault}" "${start}${end}")
  compare("${name} with a wide track" "${fault}" "${old}" "${complete}")
  cp_assert_match("${problems}" "(clearance|shorting_items) " "${name}: the comparison finds an error")
endfunction()

check_board(six-layers 7)
check_board(removed-copper 5)
check_board(two-layers 7)
# Its passage is 0.9 mm wide, and a new via needs 1.1 mm. So the net stays open.
route_board(via-hole 0)
route_board(pad-clearance 1)
route_board(blind-vias 1)
route_board(margin 1)
route_board(hole-drawing 1)
# The pad is nearer to the lines of KiCad than the clearance, so no track can leave it.
route_board(curve 0)
route_board(curve-edge 0)
route_board(curve-error 0)
route_board(arc-circle 1)
route_board(round-board 4)
message(STATUS "PASS installed_route_real_kicad")
