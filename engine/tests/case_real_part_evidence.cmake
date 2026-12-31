# Ticket #8: stock lookup in the pinned KiCad 10 libraries. This case reads
# the installed libraries and copies nothing from them.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

foreach(required CLI REAL_KICAD_CLI REAL_KICAD_SHARE REAL_KICAD_COMMIT
    SWEEP_EXE SOURCE_DIR)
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
    "COPPERLINE_KICAD_TIMEOUT_MS=25000"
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
cp_json_assert_eq("${out}" "10.0.9+${REAL_KICAD_COMMIT}" "resistor revision"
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

# Each part record of the shipped reference circuits agrees with the installed
# symbols and footprints. A new record is in this check without a change here.
file(GLOB shipped "${SOURCE_DIR}/reference-circuits/*/parts/*.json")
list(LENGTH shipped shipped_count)
if(shipped_count LESS 6)
  message(FATAL_ERROR "only ${shipped_count} shipped part records")
endif()
foreach(record IN LISTS shipped)
  get_filename_component(name "${record}" NAME_WE)
  real_check(0 verified_match "shipped ${name}" "${record}")
  cp_json_assert_eq("${out}" "pass" "shipped ${name}" footprint checks body)
endforeach()

# Control: the nominal body of the regulator is not the outline that KiCad has.
file(READ "${SOURCE_DIR}/reference-circuits/adjustable-linear-regulator/parts/lm317dcyr.json"
  text)
string(REPLACE "\r" "" text "${text}")
string(REGEX REPLACE "\"body_mm\": \\[[^]]*\\]" "\"body_mm\": [6.5, 3.5]" text
  "${text}")
file(WRITE "${base}/nominal-body.json" "${text}")
real_check(3 unresolved_evidence "nominal body" "${base}/nominal-body.json")
cp_json_assert_eq("${out}" "body_mismatch" "nominal body" footprint findings 0
  code)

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

# The stock symbol repeats the name GND at the exposed pad, and the record does
# not state that name. The symbol is not ruled out, named or not.
file(READ "${records}/stock/drv8870-hsop8.json" text)
string(REPLACE "\r" "" text "${text}")
function(exposed_pad_check label status outcome reason)
  set(edited "${text}")
  set(edits ${ARGN})
  while(edits)
    list(POP_FRONT edits from to)
    string(FIND "${edited}" "${from}" position)
    if(position EQUAL -1)
      message(FATAL_ERROR "${label}: no text ${from}")
    endif()
    string(REPLACE "${from}" "${to}" edited "${edited}")
  endwhile()
  file(WRITE "${base}/exposed-pad.json" "${edited}")
  real_check("${status}" "${outcome}" "${label}" "${base}/exposed-pad.json")
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" reason)
  if(NOT outcome STREQUAL "verified_match")
    cp_json_assert_off("${out}" "${label}: generation"
      generation_request_permitted)
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()
set(stated_pad "\"function\": \"EP\", \"symbol_names\": [\"GND\"],")
exposed_pad_check("unnamed exposed pad" 3 unresolved_evidence
  unconfirmed_functions)
cp_json_assert_eq("${out}" "Driver_Motor:DRV8870DDA" "unnamed exposed pad"
  candidates 0 library_id)
cp_json_assert_eq("${out}" "unconfirmed" "unnamed exposed pad" candidates 0
  status)
cp_json_assert_eq("${out}" "function_unconfirmed" "unnamed exposed pad"
  candidates 0 findings 0 code)
exposed_pad_check("unnamed symbol" 3 unresolved_evidence unconfirmed_functions
  "\"DRV8870DDA\"" "\"ZQ77\"" "DRV8870DDAR" "ZQ77-1")
exposed_pad_check("stated exposed pad" 0 verified_match compatible_symbol
  "\"function\": \"EP\"," "${stated_pad}")
exposed_pad_check("only a type differs" 3 unresolved_evidence
  type_or_unit_conflict "\"function\": \"EP\"," "${stated_pad}"
  "\"passive\"" "\"input\"" "\"DRV8870DDA\"" "\"ZQ77\"" "DRV8870DDAR" "ZQ77-1")
# Control: a real exchange of the two supply pins stays incompatible.
exposed_pad_check("exchanged supply" 3 unresolved_evidence
  type_or_unit_conflict "\"VM\"" "\"SAVED\"" "\"GND\"" "\"VM\""
  "\"SAVED\"" "\"GND\"")
cp_json_assert_eq("${out}" "incompatible" "exchanged supply" candidates 0
  status)
cp_json_assert_eq("${out}" "swapped_pin" "exchanged supply" candidates 0
  findings 0 code)

# A record that has only the names of the MCP6002 data sheet and the supply
# pins in unit 1. The stock symbol uses other names and a supply unit. Without
# a proof it stays open, and the list shows it.
file(READ "${records}/stock/lm358-soic8.json" text)
string(REPLACE "\r" "" text "${text}")
string(REGEX REPLACE "\"symbol_names\": \\[[^]]*\\],[ \n]*" "" text "${text}")
string(REPLACE "LM358DR" "MCP6002-I/SN" text "${text}")
string(REPLACE "\"LM358\"" "" text "${text}")
string(REPLACE "\"unit\": 3" "\"unit\": 1" text "${text}")
foreach(pair IN ITEMS OUT1=VOUTA IN1-=VINA- IN1+=VINA+ IN2+=VINB+ IN2-=VINB-
    OUT2=VOUTB V-=VSS V+=VDD)
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 from)
  list(GET pair 1 to)
  string(REPLACE "\"function\": \"${from}\"" "\"function\": \"${to}\"" text
    "${text}")
endforeach()
file(WRITE "${base}/mcp6002.json" "${text}")
real_check(3 unresolved_evidence "data sheet names" "${base}/mcp6002.json")
real_check(3 unresolved_evidence "data sheet names list" "${base}/mcp6002.json"
  --open-symbols)
cp_json_assert_eq("${out}" "type_or_unit_conflict" "data sheet names" reason)
cp_json_assert_off("${out}" "data sheet names generation"
  generation_request_permitted)
cp_json_assert_on("${out}" "data sheet names" open_symbols complete)
cp_json_get(open_count error "${out}" open_symbols count)
if(open_count LESS 1000)
  message(FATAL_ERROR "data sheet names: only ${open_count} open symbols")
endif()
# Count the symbols before the correct symbol.
string(FIND "${out}" "\"library_id\":\"Amplifier_Operational:MCP6002-xSN\""
  position)
if(position EQUAL -1)
  message(FATAL_ERROR "data sheet names: MCP6002-xSN is not in the list")
endif()
string(SUBSTRING "${out}" 0 ${position} text)
string(REGEX MATCHALL "\"differences\":" others "${text}")
list(LENGTH others better)
if(better GREATER 63)
  message(FATAL_ERROR "data sheet names: ${better} symbols before MCP6002-xSN")
endif()

# The stock footprint of this connector has no pad for the pin without a
# connection, and its symbol has that pin. The symbol is correct for the part.
real_check(3 unresolved_evidence "connector" "${records}/stock/rj45-halo.json"
  --open-symbols)
cp_json_assert_off("${out}" "connector generation"
  generation_request_permitted)
cp_json_assert_on("${out}" "connector list" open_symbols complete)
cp_json_assert_eq("${out}" "Connector:RJ45_Halo_HFJ11-x2450ERL" "connector"
  open_symbols symbols 0 library_id)

# Each stock symbol with an installed footprint. A record with the pads of that
# footprint and the names of the symbol must not rule the symbol out. The list
# of exceptions has the errors of the libraries and their explanations.
# It reads each library and needs about 10 seconds alone, and more than 40
# seconds with four busy programs for each processor.
set(CP_RUN_TIMEOUT 200)
cp_run("${base}/cwd" out err result "${SWEEP_EXE}" "${REAL_KICAD_SHARE}")
unset(CP_RUN_TIMEOUT)
cp_assert_eq("${result}" "0" "sweep exit (${err})")
string(REGEX MATCH "SWEEP symbols [^\n]*" totals "${out}")
message(STATUS "${totals}")
string(REGEX MATCH " compatible ([0-9]+) open ([0-9]+) " counts "${totals}")
if("${counts}" STREQUAL "" OR CMAKE_MATCH_1 LESS 15000
   OR CMAKE_MATCH_2 LESS 500)
  message(FATAL_ERROR "sweep: too few symbols: ${totals}")
endif()
string(REGEX MATCHALL "RULED_OUT [^\r\n]+" ruled_out "${out}")
list(TRANSFORM ruled_out REPLACE "^RULED_OUT " "")
file(STRINGS "${records}/stock/ruled-out.txt" known REGEX "^[^#]")
list(SORT ruled_out)
list(SORT known)
cp_assert_eq("${ruled_out}" "${known}" "stock symbols that are ruled out")

# A part with a pinout that no stock symbol has. The pin numbers are usual, so
# no proof rules out each symbol. A miss needs the statement of a reviewer.
real_check(3 unresolved_evidence "no stock symbol"
  "${records}/stock/no-stock-sensor.json")
cp_json_assert_off("${out}" "no stock symbol generation"
  generation_request_permitted)
string(JSON digest GET "${out}" open_symbols digest)
string(JSON count GET "${out}" open_symbols count)
file(READ "${records}/stock/no-stock-sensor.json" text)
set(statement "\"reviewed_rejection\": {\"reviewer\": \"R. Example\", \"date\": \"2026-12-22\", \"reason\": \"Test statement\", \"symbol_count\": ${count}, \"digest\": \"${digest}\", \"named_symbols\": []}")
string(REPLACE "\"schema\":" "${statement}, \"schema\":" text "${text}")
file(WRITE "${base}/rejected.json" "${text}")
real_check(3 confirmed_miss "reviewed rejection" "${base}/rejected.json")
cp_json_assert_eq("${out}" "reviewed_rejection" "reviewed rejection" reason)
cp_json_assert_eq("${out}" "reviewed_rejection" "reviewed rejection" binding
  miss_basis)
cp_json_assert_eq("${out}" "R. Example" "reviewed rejection"
  reviewed_rejection reviewer)
cp_json_assert_on("${out}" "reviewed rejection generation"
  generation_request_permitted)
# The same statement in another record is stale.
string(REPLACE "CPX100DR" "CPX101DR" text "${text}")
file(WRITE "${base}/rejected.json" "${text}")
real_check(3 unresolved_evidence "stale rejection" "${base}/rejected.json")
cp_json_assert_eq("${out}" "stale_rejection" "stale rejection" reason)
cp_json_assert_off("${out}" "stale rejection generation"
  generation_request_permitted)

cp_snapshot("${REAL_KICAD_SHARE}/template" after)
cp_snapshot("${REAL_KICAD_SHARE}/symbols" after_symbols)
cp_assert_unchanged("${before}" "${after}" "library tables")
cp_assert_unchanged("${before_symbols}" "${after_symbols}" "symbol libraries")
message(STATUS "PASS installed_real_part_evidence")
