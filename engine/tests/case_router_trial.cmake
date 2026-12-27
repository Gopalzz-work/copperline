# The part of the router comparison (#69) that needs no router: the generated
# board is the same on each computer, and the check accepts a recorded result of
# the tscircuit router and refuses a changed one.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(board generated:1:9:2)
function(trial label expected pattern)
  execute_process(COMMAND "${TRIAL}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT "${result}" STREQUAL "${expected}" OR NOT "${output}" MATCHES "${pattern}")
    message(FATAL_ERROR "${label}: exit ${result}\n${output}")
  endif()
endfunction()

trial(job 0 "\"pads\":41,.*\"locked\":2,\"connections\":20" job ${board} "${WORK}" 60000)
file(READ "${WORK}/copperline.dsn" design)
string(REPLACE "\r\n" "\n" design "${design}")
string(SHA256 hash "${design}")
cp_assert_eq("${hash}" "f32c6078d66c076cc7a87dd0b6d168b901ccafee181d0b22ae6d273db9d99283" "the generated board")

trial(missing 1 "router_no_result" check ${board} "${WORK}")
file(READ "${FIXTURES}/router-trial/generated-1-9-2.ses" session)
file(WRITE "${WORK}/copperline.ses" "${session}")
set(complete "\"ok\":true,\"complete\":true,\"nets\":8,\"connections\":20,\"unrouted\":0,\"by_zones\":0,\"outside\":0,\"near_vias\":0,\"near_rings\":0")
trial(accepted 0 "${complete}.*\"distances_open\":true" check ${board} "${WORK}")

# An accepted session is not always complete: without one track, with a new hole that is
# too near to another one, and with a hole at the nearest good place.
function(changed_session label from to expected pattern)
  string(REPLACE "${from}" "${to}" changed "${session}")
  if("${changed}" STREQUAL "${session}")
    message(FATAL_ERROR "${label}: the recorded session does not have ${from}")
  endif()
  file(WRITE "${WORK}/copperline.ses" "${changed}")
  trial(${label} ${expected} "${pattern}" check ${board} "${WORK}")
endfunction()
changed_session(missing_track "(wire (path l0 4000 96942 -266350 72250 -240000))" "" 0
  "\"ok\":true,\"complete\":false,.*\"unrouted\":1,")
set(hole "(via v0 154866 -215109)")
changed_session(near_hole "${hole}" "${hole} (via v0 160265 -215109)" 0
  "\"ok\":true,\"complete\":false,.*\"unrouted\":0,.*\"near_vias\":[12],")
# The same for the hole of a pad: 1.02 mm in a pad of 1.7 mm, as on the board for KiCad.
changed_session(near_pad_hole "(net n0\n" "(net n0\n (via v0 248900 -67300)" 0
  "\"ok\":true,\"complete\":false,.*\"unrouted\":0,.*\"near_vias\":1,")
changed_session(far_pad_hole "(net n0\n" "(net n0\n (via v0 249200 -67300)" 0 "${complete}")
changed_session(far_hole "${hole}" "${hole} (via v0 160467 -215109)" 0 "${complete}")
changed_session(changed "(net n4\n" "(net n5\n" 1 "\"ok\":false,\"complete\":false,\"reason\":\"session_short\"")

# Two pairs of the 41 pads are connected without a router.
file(READ "${WORK}/groups.json" groups)
string(JSON connections GET "${groups}" connections)
cp_assert_eq("${connections}" "20" "the number of the missing connections")
string(JSON pads LENGTH "${groups}" groups)
cp_assert_eq("${pads}" "41" "the number of the pads")
string(JSON left GET "${groups}" groups 37)
string(JSON right GET "${groups}" groups 38)
cp_assert_eq("${left}" "${right}" "the group of two connected pads")
string(JSON other GET "${groups}" groups 39)
if("${left}" STREQUAL "${other}")
  message(FATAL_ERROR "pads without a connection are in one group")
endif()

string(JSON pieces LENGTH "${groups}" copper)
cp_assert_eq("${pieces}" "0" "the locked copper that is connected to no pad")

# A KiCad board with locked copper that is connected to no pad: two tracks of net A in line on
# the back, and a via of net A. The track of net B is on a pad. cp_ses_count counts the two
# tracks as one piece, and the via as one. A zone is between the pads and the tracks in its list.
set(copper "
 (zone (net \"G\") (layer \"B.Cu\") (hatch edge 0.5) (connect_pads (clearance 0.2)) (min_thickness 0.2)
  (fill yes) (polygon (pts (xy 20 12) (xy 28 12) (xy 28 18) (xy 20 18))))
 (segment (start 10 5) (end 11 5) (width 0.25) (locked yes) (layer \"B.Cu\") (net \"A\"))
 (segment (start 11 5) (end 12 5) (width 0.25) (locked yes) (layer \"B.Cu\") (net \"A\"))
 (via (at 15 8) (size 0.6) (drill 0.3) (locked yes) (layers \"F.Cu\" \"B.Cu\") (net \"A\"))
 (segment (start 5 15) (end 8 15) (width 0.25) (locked yes) (layer \"F.Cu\") (net \"B\"))
 (segment (start 20 5) (end 20 15) (width 0.25) (layer \"F.Cu\") (net \"A\"))")
function(kicad_board name lines)
  file(WRITE "${WORK}/${name}.kicad_pcb" "(kicad_pcb (version 20260206) (generator \"pcbnew\")
 (generator_version \"10.0\") (general (thickness 1.6)) (paper \"A4\")
 (layers (0 \"F.Cu\" signal) (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))
 (footprint \"t:a\" (layer \"F.Cu\") (at 0 0)
  (pad \"1\" smd rect (at 5 5) (size 1 1) (layers \"F.Cu\") (net \"A\"))
  (pad \"2\" smd rect (at 25 5) (size 1 1) (layers \"F.Cu\") (net \"A\"))
  (pad \"3\" smd rect (at 5 15) (size 1 1) (layers \"F.Cu\") (net \"B\"))
  (pad \"4\" smd rect (at 25 15) (size 1 1) (layers \"F.Cu\") (net \"B\")))
 (gr_rect (start 0 0) (end 30 20) (stroke (width 0.05) (type solid)) (fill no) (layer \"Edge.Cuts\"))${lines}
)\n")
endfunction()
kicad_board(separate "${copper}")
trial(separate 0 "\"locked\":5,\"connections\":4" job "${WORK}/separate.kicad_pcb" "${WORK}" 60000)
file(READ "${WORK}/groups.json" groups)
string(JSON pads LENGTH "${groups}" groups)
cp_assert_eq("${pads}" "4" "the number of the pads of the KiCad board")
set(places "")
foreach(index 0 1 2 3 4)
  foreach(member net layer x y)
    string(JSON value GET "${groups}" copper ${index} ${member})
    string(APPEND places "${value} ")
  endforeach()
  string(JSON group_${index} GET "${groups}" copper ${index} group)
endforeach()
string(JSON pieces LENGTH "${groups}" copper)
cp_assert_eq("${pieces}" "5" "the two ends of each track and the via")
cp_assert_eq("${places}" "n0 l1 -5000.0 5000.0 n0 l1 -4000.0 5000.0 n0 l1 -4000.0 5000.0 n0 l1 -3000.0 5000.0 n0  0.0 2000.0 " "the places of the copper")
if(NOT "${group_0} ${group_1} ${group_2}" STREQUAL "${group_3} ${group_3} ${group_3}"
   OR "${group_0}" STREQUAL "${group_4}")
  message(FATAL_ERROR "the tracks and the via are not two groups: ${groups}")
endif()

# The custom rules next to the board. The result repeats what the job says. A directory with
# this name cannot be read, and that is not "none".
file(WRITE "${WORK}/copperline.ses" "${session}")
trial(generated_rules 0 "\"custom_rules\":\"none\"" check ${board} "${WORK}")
trial(no_rules 0 "\"custom_rules\":\"none\"" job "${WORK}/separate.kicad_pcb" "${WORK}" 60000)
file(WRITE "${WORK}/separate.kicad_dru" "(version 1)\n# No rule.\n")
trial(only_version 0 "\"custom_rules\":\"none\"" job "${WORK}/separate.kicad_pcb" "${WORK}" 60000)
file(WRITE "${WORK}/separate.kicad_dru" "(version 1)\n(rule a (constraint clearance (min 1mm)))\n")
trial(rules 0 "\"custom_rules\":\"not_used\"" job "${WORK}/separate.kicad_pcb" "${WORK}" 60000)
# The same in the result of an accepted session, here one without tracks.
kicad_board(plain "")
file(WRITE "${WORK}/plain.kicad_dru" "(rule a (constraint clearance (min 1mm)))\n")
file(WRITE "${WORK}/copperline.ses" "(session copperline
  (base_design copperline)
  (placement (resolution um 10) (component i0 (place c0 0 0 front 0)))
  (was_is)
  (routes (resolution um 10) (parser) (library_out) (network_out)))\n")
trial(rules_result 0 "\"complete\":false,.*\"unrouted\":2,.*\"custom_rules\":\"not_used\"" check "${WORK}/plain.kicad_pcb" "${WORK}")
file(REMOVE "${WORK}/separate.kicad_dru")
file(MAKE_DIRECTORY "${WORK}/separate.kicad_dru")
trial(unreadable_rules 1 "invalid_trial_board.*custom rules" job "${WORK}/separate.kicad_pcb" "${WORK}" 60000)

# The trial refuses a board that the engine refuses before the route, for both routers.
string(REPLACE "(end 8 15)" "(end 5 5)" short "${copper}")
kicad_board(short "${short}")
trial(short 1 "\"ok\":false,\"reason\":\"board_short\"" job "${WORK}/short.kicad_pcb" "${WORK}" 60000)
kicad_board(joined "
 (segment (start 5 5) (end 25 5) (width 0.25) (locked yes) (layer \"F.Cu\") (net \"A\"))
 (segment (start 5 15) (end 25 15) (width 0.25) (locked yes) (layer \"F.Cu\") (net \"B\"))")
trial(joined 1 "\"ok\":false,\"reason\":\"no_connections\"" job "${WORK}/joined.kicad_pcb" "${WORK}" 60000)

trial(name 1 "invalid_board" job x "${WORK}" 60000)
trial(large 1 "invalid_board" job generated:1:401:2 "${WORK}" 60000)
trial(layers 1 "invalid_board" job generated:1:9:3 "${WORK}" 60000)
trial(time 1 "invalid_timeout" job ${board} "${WORK}" 10)
trial(arguments 2 "usage" job ${board})
