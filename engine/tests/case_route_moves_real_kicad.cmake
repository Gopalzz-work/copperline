# A move of an own track, compared with the real KiCad (#66). KiCad saves the board between the two calls,
# and the track is still own after that. After the move, both nets are complete for KiCad, there is no new
# error, and each object of the person is there. Only the two walls (net W) have no connection.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake" NO_POLICY_SCOPE)
set(CP_RUN_TIMEOUT 60)
foreach(required REAL_KICAD_CLI ROUTER)
  if(NOT DEFINED ${required} OR NOT EXISTS "${${required}}")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/route-moves")
set(project "${base}/p")
set(board "${project}/p.kicad_pcb")
cp_make_empty("${base}")
cp_make_empty("${base}/home")
cp_make_empty("${project}")
include("${SCRIPTS}/route_kicad.cmake" NO_POLICY_SCOPE)

function(route label wanted)
  cp_run("${base}" out err status "${ROUTER}" ${ARGN})
  cp_assert_eq("${status}${err}" "0" "${label}: ${out}")
  cp_assert_match("${out}" "${wanted}" "${label}")
endfunction()

configure_file("${SCRIPTS}/route_boards/move.kicad_pcb" "${board}" COPYONLY)
configure_file("${SCRIPTS}/route_boards/move.kicad_pro" "${project}/p.kicad_pro" COPYONLY)
file(WRITE "${project}/p.kicad_sch" "(kicad_sch (version 20260306) (generator \"old\") (uuid \"11111111-1111-4111-8111-111111111111\"))\n")
check_with_kicad("before the route" "${board}")
set(before "${result}")
cp_assert_match("${open}" "\\[A\\]" "A is open before the route")
cp_assert_match("${open}" "\\[B\\]" "B is open before the route")
file(REMOVE "${board}.json")

route("the first call" "answer A state 1 .*recorded 1\ndone" apply "${project}" p layers=1 no_vias=1 net=A)
file(REMOVE_RECURSE "${project}.copperline" "${project}.copperline-preview")
cp_run("${base}" out err status "${CMAKE_COMMAND}" -E env "HOME=${base}/home"
  "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home" "LC_ALL=C"
  "${REAL_KICAD_CLI}" pcb upgrade --force "${board}")
cp_assert_eq("${status}" "0" "KiCad saves the board (${out}${err})")
file(READ "${board}" text)
cp_assert_match("${text}" "\n\t\\(segment\n" "the board has the form of KiCad")
route("after KiCad" "^record good own 1 missing 0 changed 0 locked 0 grouped 0 doubled 0" list "${project}" p)

# A person draws a zone of A over the own track. It touches no pad. KiCad would report a zone that is not
# connected any more only as the warning isolated_copper. So A stays, and B is open.
file(COPY "${project}/" DESTINATION "${base}/zone")
set(zone_board "${base}/zone/p.kicad_pcb")
string(REGEX REPLACE "\n\\)[ \n]*$" "\n (zone (net \"A\") (layer \"F.Cu\") (uuid \"00000000-0000-4000-8000-0000000000f1\") (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.25) (fill yes (thermal_gap 0.5) (thermal_bridge_width 0.5)) (polygon (pts (xy 7 7.5) (xy 9 7.5) (xy 9 8.5) (xy 7 8.5))))\n)\n" text "${text}")
file(WRITE "${zone_board}" "${text}")
cp_run("${base}" out err status "${CMAKE_COMMAND}" -E env "HOME=${base}/home"
  "XDG_CONFIG_HOME=${base}/home" "KICAD_CONFIG_HOME=${base}/home" "LC_ALL=C"
  "${REAL_KICAD_CLI}" pcb drc --refill-zones --save-board --severity-all --format json -o "${base}/zone.json" "${zone_board}")
cp_assert_eq("${status}" "0" "KiCad fills the zone (${out}${err})")
file(READ "${zone_board}" text)
cp_assert_match("${text}" "\\(filled_polygon" "the zone is filled")
route("the call with a zone" "answer B state 3 [^\n]* moved 0 added 0 .*no edit\ndone"
  apply "${base}/zone" p layers=1 no_vias=1 net=B)
file(READ "${base}/zone.json" text)
if(text MATCHES "isolated_copper")
  message(FATAL_ERROR "The zone is not connected: ${text}")
endif()

route("the second call" "answer B state 1 [^\n]* moved 1 added 1 .*moved A.*recorded 1\ndone"
  apply "${project}" p layers=1 no_vias=1 net=B)
check_with_kicad("after the move" "${board}")
cp_assert_eq("${result}" "${before}" "KiCad has no new error")
if(open MATCHES "\\[A\\]" OR open MATCHES "\\[B\\]" OR NOT open MATCHES "\\[W\\]")
  message(FATAL_ERROR "KiCad has a missing connection of A or B: ${open}")
endif()
file(READ "${board}" text)
foreach(number IN ITEMS 00 01 02 03)
  cp_assert_match("${text}" "00000000-0000-4000-8000-0000000000${number}" "the object ${number} of the person")
endforeach()
message(STATUS "PASS installed_route_moves_real_kicad")
