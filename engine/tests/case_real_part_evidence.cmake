# Ticket #8: stock lookup in the pinned KiCad 10 libraries. This case reads
# the installed libraries and copies nothing from them.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

foreach(required CLI REAL_KICAD_CLI REAL_KICAD_SHARE REAL_KICAD_COMMIT)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/real-part-evidence")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
set(records "${FIXTURES}/part-evidence")

function(real_check status outcome label)
  cp_run("${base}/cwd" out err result
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${REAL_KICAD_CLI}"
    "KICAD_SHARE=${REAL_KICAD_SHARE}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" check part ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_json_assert_eq("${out}" "${outcome}" "${label}: outcome" outcome)
  cp_json_assert_eq("${out}" "complete" "${label}: search" search status)
  cp_json_get(libraries error "${out}" search libraries)
  cp_json_assert_eq("${out}" "${libraries}" "${label}: libraries" search
    libraries_read)
  if(libraries LESS 200)
    message(FATAL_ERROR "${label}: only ${libraries} stock libraries")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

cp_snapshot("${REAL_KICAD_SHARE}/template" before)
cp_snapshot("${REAL_KICAD_SHARE}/symbols" before_symbols)

# S7: a generic two-terminal part, a multi-unit part and a package variant.
real_check(0 verified_match "resistor" "${records}/records/resistor.json")
cp_json_assert_eq("${out}" "Device:R" "resistor" selection library_id)
cp_json_assert_eq("${out}" "10.0.8+${REAL_KICAD_COMMIT}" "resistor revision"
  selection library_revision)
real_check(0 verified_match "amplifier" "${records}/stock/lm358-soic8.json")
cp_json_assert_eq("${out}" "Amplifier_Operational:LM358" "amplifier" selection
  library_id)
cp_json_assert_eq("${out}" "LM2904" "amplifier alias" selection extends)
cp_json_length("${out}" pins selection pin_map)
cp_assert_eq("${pins}" "8" "amplifier pin map")
string(JSON binding GET "${out}" binding)
file(WRITE "${base}/binding.json" "${binding}")
real_check(0 verified_match "amplifier review"
  "${records}/stock/lm358-soic8.json" --reviewed "${base}/binding.json")
cp_json_assert_eq("${out}" "current" "amplifier review" review status)
real_check(0 verified_match "regulator" "${records}/stock/mcp1700-sot23.json")
cp_json_assert_eq("${out}" "Regulator_Linear:MCP1700x-330xxTT" "regulator"
  selection library_id)

# S7: the similar name of another package has the wrong pinout.
file(READ "${records}/stock/mcp1700-sot23.json" text)
string(REPLACE "MCP1700x-330xxTT" "MCP1700x-330xxTO" text "${text}")
file(WRITE "${base}/similar.json" "${text}")
real_check(3 unresolved_evidence "similar name" "${base}/similar.json")
cp_json_assert_eq("${out}" "Regulator_Linear:MCP1700x-330xxTO" "similar name"
  candidates 0 library_id)
cp_json_assert_eq("${out}" "incompatible" "similar name" candidates 0 status)
cp_json_assert_eq("${out}" "TO-92" "similar name" candidates 0
  alternate_package)
cp_json_assert_off("${out}" "similar name generation"
  generation_request_permitted)

# The same part without its names. Each symbol with the same numbers, types and
# units stays open, so the result is not a miss.
file(READ "${records}/stock/mcp1700-sot23.json" text)
string(REPLACE "\r" "" text "${text}")
string(REGEX REPLACE "\"symbol_names\": \\[[^]]*\\],[ \n]*" "" text "${text}")
string(REPLACE "\"MCP1700x-330xxTT\"" "" text "${text}")
string(REPLACE "MCP1700T-3302E/TT" "ZQ77-1" text "${text}")
file(WRITE "${base}/no-names.json" "${text}")
real_check(3 unresolved_evidence "no names" "${base}/no-names.json")
cp_json_assert_eq("${out}" "unconfirmed_functions" "no names" reason)
cp_json_assert_off("${out}" "no names generation" generation_request_permitted)
cp_json_get(open_count error "${out}" search unconfirmed_unlisted_count)
if(open_count LESS 100)
  message(FATAL_ERROR "no names: only ${open_count} open stock symbols")
endif()

# A part with a pinout that no stock symbol has is a confirmed miss.
real_check(3 confirmed_miss "confirmed miss"
  "${records}/stock/no-stock-sensor.json")
cp_json_assert_on("${out}" "confirmed miss generation"
  generation_request_permitted)

cp_snapshot("${REAL_KICAD_SHARE}/template" after)
cp_snapshot("${REAL_KICAD_SHARE}/symbols" after_symbols)
cp_assert_unchanged("${before}" "${after}" "library tables")
cp_assert_unchanged("${before_symbols}" "${after_symbols}" "symbol libraries")
message(STATUS "PASS installed_real_part_evidence")
