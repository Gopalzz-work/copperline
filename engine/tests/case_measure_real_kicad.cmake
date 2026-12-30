# Paired runs of the measurements and the real KiCad (#58, C7). PART is the
# name of a generated board, or "fixtures". See measure_kicad_tool.c.
#
# The tool measures all objects of the board, and writes custom rules with a
# limit just above and just below each value. KiCad must have the same verdict
# for each limit. The list of the results is exact: a rule without a compared
# object, or one more known difference, is a failure too.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/test_helpers.cmake")
foreach(required TOOL FIXTURES WORK REAL_KICAD_CLI PART)
  if(NOT DEFINED ${required})
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

set(base "${WORK}/measure-kicad-${PART}")
cp_make_empty("${base}")
execute_process(COMMAND "${REAL_KICAD_CLI}" version --format plain
  OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE result TIMEOUT 30)
cp_assert_eq("${result}" "0" "read the KiCad version")

function(run_tool)
  execute_process(COMMAND "${TOOL}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "${ARGN}: ${result} ${output}${error}")
  endif()
  set(tool_output "${output}" PARENT_SCOPE)
endfunction()

# Check the board in one directory with KiCad. Each run has its own home and
# temporary directory, because two programs in one directory can disturb each
# other.
function(run_kicad dir)
  cp_make_empty("${dir}/temporary")
  cp_make_empty("${dir}/home")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "HOME=${dir}/home" "XDG_CONFIG_HOME=${dir}/home" "KICAD_CONFIG_HOME=${dir}/home"
      "TMPDIR=${dir}/temporary" "TEMP=${dir}/temporary" "TMP=${dir}/temporary" "LC_ALL=C"
      "${REAL_KICAD_CLI}" pcb drc --severity-all --format=json --units=mm
      --all-track-errors -o report.json b.kicad_pcb
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT result EQUAL 0 OR NOT EXISTS "${dir}/report.json")
    message(FATAL_ERROR "KiCad in ${dir}: ${result} ${output}${error}")
  endif()
endfunction()

# source is a fixture, or the number of the random board. The other arguments
# are the results of the rules, without the measuring error.
function(compare_board name source)
  set(dir "${base}/${name}")
  set(board "${dir}/b.kicad_pcb")
  file(MAKE_DIRECTORY "${dir}")
  if(source MATCHES "^[0-9]+$")
    run_tool(make "name=${name}" "seed=${source}" "out=${board}")
  else()
    file(COPY_FILE "${FIXTURES}/${source}" "${board}")
  endif()
  foreach(round RANGE 5)
    file(MAKE_DIRECTORY "${dir}/round${round}")
  endforeach()
  run_tool(plan "board=${board}" "dir=${dir}")
  if(NOT tool_output MATCHES "rounds=([0-9;]*)")
    message(FATAL_ERROR "${name} has no plan: ${tool_output}")
  endif()
  set(rounds "${CMAKE_MATCH_1}")
  foreach(round IN LISTS rounds)
    if(NOT round STREQUAL "")
      file(COPY_FILE "${board}" "${dir}/round${round}/b.kicad_pcb")
      run_kicad("${dir}/round${round}")
    endif()
  endforeach()
  string(REPLACE ";" "," rounds "${rounds}")
  run_tool(compare "board=${board}" "dir=${dir}" "rounds=${rounds}" "version=${version}")
  message(STATUS "${name}:\n${tool_output}")
  string(REGEX REPLACE " \\[error [0-9.]+\\]" "" results "${tool_output}")
  set(expected "")
  foreach(row IN LISTS ARGN)
    string(APPEND expected "${row}\n")
  endforeach()
  cp_assert_eq("${results}" "${expected}" "the results of each rule for ${name}")
endfunction()

# ---- The boards ----

if(PART STREQUAL "routes")
  compare_board(routes 3
    "matching.group_spread: 36 objects, 36 compared, 69 limits, 0 not checked"
    "matching.via_difference: 36 objects, 36 compared, 66 limits, 0 not checked"
    "impedance.trace_width: 111 objects, 111 compared, 329 limits, 0 not checked"
    "critical.spacing: 110 objects, 110 compared, 217 limits, 0 not checked, 1 arc"
    "current.copper_width: 114 objects, 110 compared, 217 limits, 4 not checked, 72 track"
    "mechanics.courtyard_overlaps: 280 objects, 0 compared, 0 limits, 280 not checked"
    "general.trace_length: 111 objects, 107 compared, 321 limits, 4 not checked"
    "general.via_count: 111 objects, 107 compared, 284 limits, 4 not checked")
elseif(PART STREQUAL "walls")
  compare_board(walls 1
    "matching.group_spread: 16 objects, 16 compared, 32 limits, 0 not checked"
    "matching.via_difference: 16 objects, 16 compared, 32 limits, 0 not checked"
    "impedance.trace_width: 48 objects, 48 compared, 144 limits, 0 not checked"
    "critical.spacing: 60 objects, 60 compared, 120 limits, 0 not checked"
    "current.copper_width: 48 objects, 48 compared, 96 limits, 0 not checked, 35 track, 12 branch"
    "mechanics.courtyard_overlaps: 109 objects, 0 compared, 0 limits, 109 not checked"
    "general.trace_length: 48 objects, 48 compared, 144 limits, 0 not checked"
    "general.via_count: 48 objects, 48 compared, 132 limits, 0 not checked")
  # On this board, KiCad also names a net without copper on the layer of the narrow place: other-net.
  compare_board(walls 105
    "matching.group_spread: 16 objects, 16 compared, 32 limits, 0 not checked"
    "matching.via_difference: 16 objects, 16 compared, 32 limits, 0 not checked"
    "impedance.trace_width: 48 objects, 48 compared, 144 limits, 0 not checked"
    "critical.spacing: 60 objects, 60 compared, 120 limits, 0 not checked"
    "current.copper_width: 48 objects, 48 compared, 96 limits, 0 not checked, 29 track, 12 branch, 1 other-net"
    "mechanics.courtyard_overlaps: 109 objects, 0 compared, 0 limits, 109 not checked"
    "general.trace_length: 48 objects, 48 compared, 144 limits, 0 not checked"
    "general.via_count: 48 objects, 48 compared, 132 limits, 0 not checked")
elseif(PART STREQUAL "pairs")
  compare_board(pairs 28
    "matching.group_spread: 23 objects, 23 compared, 46 limits, 0 not checked"
    "matching.pair_skew: 35 objects, 35 compared, 54 limits, 0 not checked"
    "matching.via_difference: 23 objects, 23 compared, 27 limits, 0 not checked"
    "pair.gap: 35 objects, 35 compared, 105 limits, 0 not checked, 6 not-parallel, 12 from-pads, 4 corner"
    "pair.uncoupled_length: 35 objects, 35 compared, 64 limits, 0 not checked, 22 from-pads"
    "impedance.trace_width: 70 objects, 70 compared, 210 limits, 0 not checked"
    "critical.spacing: 70 objects, 70 compared, 140 limits, 0 not checked, 3 fan-out"
    "current.copper_width: 70 objects, 70 compared, 140 limits, 0 not checked, 55 track"
    "mechanics.courtyard_overlaps: 71 objects, 0 compared, 0 limits, 71 not checked"
    "general.trace_length: 70 objects, 70 compared, 210 limits, 0 not checked"
    "general.via_count: 70 objects, 70 compared, 146 limits, 0 not checked")
elseif(PART STREQUAL "sides")
  compare_board(sides 5
    "isolation.clearance: 16 objects, 16 compared, 32 limits, 0 not checked, 2 two-layers"
    "isolation.creepage: 16 objects, 16 compared, 32 limits, 0 not checked, 1 over-edge"
    "mechanics.courtyard_overlaps: 85 objects, 0 compared, 0 limits, 85 not checked")
elseif(PART STREQUAL "power")
  compare_board(power 1
    "matching.group_spread: 2 objects, 2 compared, 4 limits, 0 not checked"
    "matching.via_difference: 2 objects, 2 compared, 2 limits, 0 not checked"
    "impedance.trace_width: 8 objects, 8 compared, 16 limits, 0 not checked"
    "critical.spacing: 48 objects, 48 compared, 96 limits, 0 not checked, 32 zones"
    "current.copper_width: 32 objects, 32 compared, 64 limits, 0 not checked, 8 track, 8 branch"
    "mechanics.courtyard_overlaps: 65 objects, 0 compared, 0 limits, 65 not checked"
    "general.trace_length: 8 objects, 8 compared, 24 limits, 0 not checked"
    "general.via_count: 8 objects, 8 compared, 16 limits, 0 not checked")
elseif(PART STREQUAL "parts")
  compare_board(parts 1
    "mechanics.courtyard_overlaps: 145 objects, 145 compared, 192 limits, 0 not checked")
elseif(PART STREQUAL "fills")
  # KiCad fills the zones. Each area is a violation, and without the statement about the fills there is no result.
  set(dir "${base}/fills")
  file(MAKE_DIRECTORY "${dir}/home" "${dir}/temporary")
  run_tool(make name=fills seed=1 "out=${dir}/b.kicad_pcb")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "HOME=${dir}/home" "XDG_CONFIG_HOME=${dir}/home" "KICAD_CONFIG_HOME=${dir}/home"
      "TMPDIR=${dir}/temporary" "TEMP=${dir}/temporary" "TMP=${dir}/temporary" "LC_ALL=C"
      "${REAL_KICAD_CLI}" pcb drc --refill-zones --save-board --format=json -o report.json b.kicad_pcb
    WORKING_DIRECTORY "${dir}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${result}" "0" "fill the zones with KiCad: ${output}${error}")
  run_tool(fills "board=${dir}/b.kicad_pcb" "other=${dir}/other.kicad_pcb")
  cp_assert_eq("${tool_output}" "9 zones, 20 checks: 8 pass and 10 fail. Without a fill: 0 wrong\n"
    "the results without a fill")
elseif(PART STREQUAL "fixtures")
  # A pad of GND has a counterbore, so the width and the length of its copper are not
  # known. One part is not fitted, so its courtyard does not count.
  compare_board(all-objects boards/kicad-10/current/all-objects.kicad_pcb
    "impedance.trace_width: 2 objects, 1 compared, 3 limits, 1 not checked"
    "critical.spacing: 1 objects, 0 compared, 0 limits, 1 not checked"
    "mechanics.courtyard_overlaps: 3 objects, 2 compared, 2 limits, 1 not checked"
    "general.trace_length: 2 objects, 1 compared, 3 limits, 1 not checked"
    "general.via_count: 2 objects, 2 compared, 4 limits, 0 not checked")
  # The zone without a fill has an effect on the width and the length, but it is no via.
  # So only the number of vias also has a limit that passes.
  compare_board(legacy-items boards/kicad-10/legacy/legacy-items.kicad_pcb
    "impedance.trace_width: 1 objects, 1 compared, 2 limits, 0 not checked"
    "general.trace_length: 1 objects, 1 compared, 2 limits, 0 not checked"
    "general.via_count: 1 objects, 1 compared, 3 limits, 0 not checked")
  compare_board(proof board-proof/proof.kicad_pcb
    "impedance.trace_width: 1 objects, 1 compared, 3 limits, 0 not checked"
    "critical.spacing: 1 objects, 0 compared, 0 limits, 1 not checked"
    "current.copper_width: 1 objects, 1 compared, 2 limits, 0 not checked"
    "mechanics.courtyard_overlaps: 3 objects, 3 compared, 3 limits, 0 not checked"
    "general.trace_length: 1 objects, 1 compared, 3 limits, 0 not checked"
    "general.via_count: 1 objects, 1 compared, 3 limits, 0 not checked")
  compare_board(small board-views/small.kicad_pcb
    "impedance.trace_width: 2 objects, 2 compared, 5 limits, 0 not checked"
    "critical.spacing: 2 objects, 2 compared, 3 limits, 0 not checked, 1 fan-out"
    "current.copper_width: 3 objects, 2 compared, 3 limits, 1 not checked, 1 track"
    "mechanics.courtyard_overlaps: 5 objects, 0 compared, 0 limits, 5 not checked"
    "general.trace_length: 2 objects, 1 compared, 3 limits, 1 not checked"
    "general.via_count: 2 objects, 1 compared, 3 limits, 1 not checked")
  # This board has only a zone of the net GND. No rule has an object there.
  compare_board(zone-defaults boards/kicad-10/current/zone-defaults.kicad_pcb)
else()
  message(FATAL_ERROR "unknown board ${PART}")
endif()
