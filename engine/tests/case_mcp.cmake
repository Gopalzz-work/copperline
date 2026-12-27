# The command line and the MCP server give the same result for each operation:
# the same report bytes, exit status and open items, also for a failure and for
# an incomplete check.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)

set(base "${WORK}/mcp")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/root/parts"
  "${base}/root/many")
set(MCP_ROOT "${base}/root")
set(MCP_OPTIONS "")
set(kicad "${base}/kicad")
set(root "${base}/root")
cp_part_install("${kicad}")
cp_install_stub("${base}/other" "10.0.10"
  "1111111111111111111111111111111111111111")
cp_install_stub("${base}/failing" "10.0.9" "${part_commit}")
file(WRITE "${base}/failing/bin/stub-fail" "fail\n")
cp_prepare_project("${root}/project")
file(COPY "${FIXTURES}/schematic-check/answers" DESTINATION "${kicad}/bin")
file(TOUCH "${kicad}/bin/stub-answers")
file(COPY "${FIXTURES}/schematic-check/project/" DESTINATION
  "${root}/schematic")
cp_prepare_recorded_project("${root}/recorded")
file(MAKE_DIRECTORY "${root}/no-project")
file(COPY "${FIXTURES}/requirements" "${FIXTURES}/circuit-json"
  "${FIXTURES}/rails"
  DESTINATION "${root}")
foreach(name IN ITEMS resistor diode dual-amplifier no-stock-symbol)
  cp_part_record("${name}" "${root}/parts/${name}.json")
endforeach()
file(WRITE "${root}/broken.json" "{not json")
file(WRITE "${root}/invalid-utf8.json" "[{\"type\":\"")
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat
  "${FIXTURES}/encoding/project-invalid-utf8.json"
  OUTPUT_FILE "${root}/invalid-utf8.json" RESULT_VARIABLE result)
cp_assert_eq("${result}" "0" "invalid UTF-8 input")
mcp_environment(environment "${kicad}")
foreach(name IN ITEMS accepted other)
  cp_run("${base}/cwd" out err status ${environment} "${CLI}" generate
    expectation --project "${root}/schematic" --output "${root}/${name}.json")
  cp_assert_eq("${status}" "0" "expectation ${name}: ${out}")
  # The second file states the project before a pin moved.
  if(name STREQUAL "accepted")
    file(READ "${kicad}/bin/answers/netlist.xml" netlist)
    string(REGEX MATCH "      <node ref=\"U1\" pin=\"3\"[^\n]*\n" pin "${netlist}")
    string(REPLACE "${pin}" "" changed "${netlist}")
    string(REGEX REPLACE "(      <node ref=\"U1\" pin=\"4\"[^\n]*\n)"
      "\\1${pin}" changed "${changed}")
    file(WRITE "${kicad}/bin/answers/netlist.xml" "${changed}")
  endif()
endforeach()
file(WRITE "${kicad}/bin/answers/netlist.xml" "${netlist}")
cp_snapshot("${root}" root_before)
cp_snapshot("${kicad}" kicad_before)
set(compare_count 0)

# The envelope and the report in it never disagree about the completion, and ok,
# the exit status and the verdict agree with it. This runs for each operation.
function(expect_agreement label status report)
  foreach(name IN ITEMS ok complete verdict kind)
    string(JSON ${name} GET "${envelope}" ${name})
  endforeach()
  string(JSON report_complete ERROR_VARIABLE absent GET "${report}" complete)
  if(absent STREQUAL "NOTFOUND"
     AND NOT "${complete}" STREQUAL "${report_complete}")
    cp_fail("${label}: complete is ${complete} and the report says ${report_complete}")
  endif()
  string(JSON found ERROR_VARIABLE absent GET "${report}" selection found)
  if(absent STREQUAL "NOTFOUND" AND NOT found AND complete)
    cp_fail("${label}: an absent selection is complete")
  endif()
  if((status EQUAL 0 AND NOT ok) OR (NOT status EQUAL 0 AND ok))
    cp_fail("${label}: ok is ${ok} and the exit status is ${status}")
  endif()
  if(verdict STREQUAL "pass" AND (NOT complete OR NOT ok))
    cp_fail("${label}: a pass is not complete")
  endif()
  if(complete AND verdict MATCHES "^(error|incomplete)$")
    cp_fail("${label}: the verdict ${verdict} is complete")
  endif()
  if(kind STREQUAL "check" AND status EQUAL 0 AND NOT verdict STREQUAL "pass")
    cp_fail("${label}: the verdict ${verdict} has the exit status 0")
  endif()
endfunction()

# A report limit removes only the report. Each other member stays.
function(expect_omission label install tool arguments verdict)
  mcp_one("${install}" "${label}" "${tool}" "${arguments}")
  set(full "${envelope}")
  cp_json_assert_eq("${full}" "${verdict}" "${label}" verdict)
  set(MCP_OPTIONS --report-limit-bytes 4096)
  mcp_one("${install}" "${label}" "${tool}" "${arguments}")
  cp_json_assert_on("${envelope}" "${label}: omitted" report_truncated)
  cp_json_assert_type("${envelope}" "NULL" "${label}: omitted" report)
  cp_json_assert_eq("${envelope}" "report_limit" "${label}: omitted"
    report_omitted reason)
  string(JSON kind TYPE "${full}" error)
  if(kind STREQUAL "NULL")
    cp_json_assert_off("${answer}" "${label}: error flag" result isError)
  else()
    cp_json_assert_on("${answer}" "${label}: error flag" result isError)
  endif()
  foreach(name IN ITEMS report report_omitted report_truncated
      report_limit_bytes)
    string(JSON full REMOVE "${full}" ${name})
    string(JSON envelope REMOVE "${envelope}" ${name})
  endforeach()
  string(JSON same EQUAL "${full}" "${envelope}")
  if(NOT same)
    cp_fail("${label}: the omission changed the result:\n${full}\n${envelope}")
  endif()
endfunction()

# Compare one operation: LABEL INSTALL TOOL ARGUMENTS CLI-ARGUMENT...
# Set out to the command line report and envelope to the MCP result.
function(compare label install tool arguments)
  mcp_one("${install}" "${label}" "${tool}" "${arguments}")
  mcp_environment(environment "${install}")
  cp_run("${base}/cwd" out err status ${environment} "${CLI}" ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}: command line")
  cp_json_assert_eq("${envelope}" "${status}" "${label}: exit status"
    exit_status)
  string(REGEX REPLACE "\n$" "" report "${out}")
  string(FIND "${answer}" ",\"report_omitted\":null,\"report\":${report}}"
    position)
  if(position EQUAL -1)
    cp_fail("${label}: the reports differ:\n${out}\n${answer}")
  endif()
  string(LENGTH "${report}" length)
  cp_json_assert_eq("${envelope}" "${length}" "${label}: size" report_bytes)
  cp_json_assert_off("${envelope}" "${label}: truncated" report_truncated)
  string(JSON ok GET "${report}" ok)
  cp_json_assert_eq("${envelope}" "${ok}" "${label}: ok" ok)
  string(JSON kind ERROR_VARIABLE none TYPE "${report}" error)
  if(kind STREQUAL "OBJECT")
    foreach(member IN ITEMS category reason message)
      string(JSON value GET "${report}" error ${member})
      cp_json_assert_eq("${envelope}" "${value}" "${label}: ${member}" error
        ${member})
    endforeach()
    cp_json_assert_on("${answer}" "${label}: error flag" result isError)
  else()
    cp_json_assert_type("${envelope}" "NULL" "${label}: error" error)
    cp_json_assert_off("${answer}" "${label}: error flag" result isError)
  endif()
  expect_agreement("${label}" "${status}" "${report}")
  math(EXPR count "${compare_count}+1")
  set(compare_count "${count}" PARENT_SCOPE)
  set(out "${report}" PARENT_SCOPE)
  set(envelope "${envelope}" PARENT_SCOPE)
endfunction()

function(expect_result label verdict complete)
  cp_json_assert_eq("${envelope}" "${verdict}" "${label}: verdict" verdict)
  cp_json_assert_eq("${envelope}" "${complete}" "${label}: complete" complete)
endfunction()

function(expect_open label id state)
  cp_part_find("${envelope}" "${label}" outstanding -- id "${id}"
    state "${state}")
endfunction()

# Each part note, each issue and each limit of the report has one open item. The
# open symbols of an unresolved check have one more, with their full number.
function(expect_part_items label)
  set(expected 0)
  foreach(list IN ITEMS missing_information conflicts blockers)
    set(prefix "blocker:")
    set(member subject)
    if(list STREQUAL "missing_information")
      set(prefix "missing:")
      set(member path)
    elseif(list STREQUAL "conflicts")
      set(prefix "conflict:")
      set(member path)
    endif()
    string(JSON count LENGTH "${out}" ${list})
    math(EXPR expected "${expected}+${count}")
    set(index 0)
    while(index LESS count)
      string(JSON code GET "${out}" ${list} ${index} code)
      string(JSON subject GET "${out}" ${list} ${index} ${member})
      string(JSON message GET "${out}" ${list} ${index} message)
      cp_part_find("${envelope}" "${label}" outstanding -- id
        "${prefix}${code}:${subject}" reason "${code}" message "${message}")
      math(EXPR index "${index}+1")
    endwhile()
  endforeach()
  string(JSON count LENGTH "${out}" not_checked)
  math(EXPR expected "${expected}+${count}")
  set(index 0)
  while(index LESS count)
    string(JSON code GET "${out}" not_checked ${index} code)
    string(JSON message GET "${out}" not_checked ${index} message)
    cp_part_find("${envelope}" "${label}" outstanding -- id
      "not_checked:${code}" state not_checked reason "${code}" message
      "${message}")
    math(EXPR index "${index}+1")
  endwhile()
  string(JSON count GET "${out}" open_symbols count)
  string(JSON status GET "${out}" search status)
  if(status STREQUAL "not_run")
    cp_json_assert_type("${envelope}" "NULL" "${label}: open symbols"
      open_symbol_count)
  else()
    cp_json_assert_eq("${envelope}" "${count}" "${label}: open symbols"
      open_symbol_count)
  endif()
  string(JSON outcome GET "${out}" outcome)
  if(outcome STREQUAL "unresolved_evidence" AND count GREATER 0)
    math(EXPR expected "${expected}+1")
    string(JSON id GET "${out}" part orderable_id)
    cp_part_find("${envelope}" "${label}" outstanding -- id
      "open_symbols:${id}" state blocked reason open_symbols)
    string(JSON message GET "${envelope}" outstanding ${found_index} message)
    cp_assert_match("${message}" " ${count} stock symbols" "${label}")
  endif()
  cp_json_assert_eq("${envelope}" "${expected}" "${label}: open items"
    outstanding_count)
endfunction()

# The basis of a miss comes from the binding. All other results have none.
function(expect_basis label basis)
  string(JSON found ERROR_VARIABLE none GET "${out}" binding miss_basis)
  if(basis STREQUAL "")
    cp_json_assert_type("${envelope}" "NULL" "${label}: basis" miss_basis)
  else()
    cp_assert_eq("${found}" "${basis}" "${label}: basis of the report")
    cp_json_assert_eq("${envelope}" "${basis}" "${label}: basis" miss_basis)
  endif()
endfunction()

# Inspections and the installation inventory
compare("project" "${kicad}" inspect_project [=[{"project":"project"}]=]
  inspect "${root}/project")
expect_result("project" none ON)
expect_open("project" "not_checked:design" not_checked)
cp_json_assert_eq("${out}" "10.0.9" "selected version" toolchain selected
  version)
cp_json_assert_eq("${envelope}" "inspection" "project" kind)
compare("project file" "${kicad}" inspect_project
  [=[{"project":"project/inspect-mini.kicad_pro"}]=]
  inspect "${root}/project/inspect-mini.kicad_pro")
compare("part" "${kicad}" inspect_part
  [=[{"project":"project","reference":"R1"}]=]
  inspect "${root}/project" --part R1)
cp_json_assert_on("${out}" "part found" selection found)
compare("absent part" "${kicad}" inspect_part
  [=[{"project":"project","reference":"R99"}]=]
  inspect "${root}/project" --part R99)
expect_open("absent part" "selection:part:R99" missing)
expect_result("absent part" none OFF)
compare("net" "${kicad}" inspect_net
  [=[{"project":"project","name":"VCC"}]=] inspect "${root}/project" --net VCC)
compare("absent net" "${kicad}" inspect_net
  [=[{"project":"project","name":"-5V"}]=] inspect "${root}/project" --net -5V)
expect_open("absent net" "selection:net:-5V" missing)
expect_result("absent net" none OFF)
# A project without a part and without a net is not a completed inspection.
file(MAKE_DIRECTORY "${root}/blank")
file(WRITE "${root}/blank/blank.kicad_pro"
  "{\"meta\":{\"filename\":\"blank.kicad_pro\",\"version\":3}}")
file(WRITE "${root}/blank/blank.kicad_sch"
  "(kicad_sch (version 20260306) (generator \"case\") (uuid \"00000000-0000-4000-8000-000000000001\") (paper \"A4\") (lib_symbols) (sheet_instances (path \"/\" (page \"1\"))))")
compare("blank project" "${kicad}" inspect_project
  [=[{"project":"blank"}]=] inspect "${root}/blank")
expect_result("blank project" none OFF)
expect_open("blank project" "not_checked:content" not_checked)
file(REMOVE_RECURSE "${root}/blank")
compare("recorded profile" "${kicad}" inspect_project
  [=[{"project":"recorded"}]=] inspect "${root}/recorded")
# Neither interface selects another version or installs one.
compare("other version" "${base}/other" inspect_project
  [=[{"project":"recorded"}]=] inspect "${root}/recorded")
expect_result("other version" error OFF)
expect_open("other version" "not_checked:operation" not_checked)
cp_json_assert_type("${out}" "NULL" "no switch" toolchain selected)
string(JSON recovery GET "${out}" error recovery)
cp_json_assert_eq("${envelope}" "${recovery}" "remediation" error recovery)
compare("no installation" "" inspect_part
  [=[{"project":"project","reference":"R1"}]=]
  inspect "${root}/project" --part R1)
cp_json_assert_eq("${out}" "missing_cli" "no installation" error reason)
compare("failing tool" "${base}/failing" inspect_project
  [=[{"project":"project"}]=] inspect "${root}/project")
compare("no project" "${kicad}" inspect_project
  [=[{"project":"no-project"}]=] inspect "${root}/no-project")
compare("absent project" "${kicad}" inspect_project
  [=[{"project":"absent"}]=] inspect "${root}/absent")

# Fast lookups and previews. Each server process here has no earlier request.
compare("lookup" "${kicad}" lookup_net
  [=[{"project":"schematic","name":"GND"}]=]
  lookup "${root}/schematic" --net GND)
expect_result("lookup" none ON)
cp_json_assert_eq("${envelope}" "inspection" "lookup" kind)
expect_open("lookup" "not_checked:kicad_connections" not_checked)
expect_open("lookup" "not_checked:electrical_rules" not_checked)
string(JSON revision GET "${out}" revision)
compare("absent lookup" "${kicad}" lookup_net
  [=[{"project":"schematic","name":"NONE"}]=]
  lookup "${root}/schematic" --net NONE)
expect_result("absent lookup" none OFF)
compare("value preview" "${kicad}" preview_value
  "{\"project\":\"schematic\",\"sheet\":\"bias.kicad_sch\",\"reference\":\"R302\",\"value\":\"47k\",\"revision\":\"${revision}\"}"
  preview "${root}/schematic" --sheet bias.kicad_sch --reference R302
  --value 47k --revision "${revision}")
expect_result("value preview" none OFF)
expect_open("value preview" "not_checked:simulation" not_checked)
expect_open("value preview" "not_checked:requirements" not_checked)
compare("block preview" "${kicad}" preview_block
  [=[{"project":"schematic","sheet":"bias.kicad_sch","reference":"R302"}]=]
  preview "${root}/schematic" --sheet bias.kicad_sch --reference R302 --place)
expect_result("block preview" none OFF)
expect_open("block preview" "not_checked:drawing_review" not_checked)
compare("preview of an absent part" "${kicad}" preview_value
  [=[{"project":"schematic","sheet":"bias.kicad_sch","reference":"R9","value":"1"}]=]
  preview "${root}/schematic" --sheet bias.kicad_sch --reference R9 --value 1)
expect_result("preview of an absent part" error OFF)
string(REPEAT "0" 64 other_revision)
compare("stale revision" "${kicad}" lookup_net
  "{\"project\":\"schematic\",\"name\":\"GND\",\"revision\":\"${other_revision}\"}"
  lookup "${root}/schematic" --net GND --revision "${other_revision}")
cp_json_assert_eq("${out}" "stale_revision" "stale revision" error reason)
compare("lookup without KiCad" "" lookup_net
  [=[{"project":"schematic","name":"GND"}]=]
  lookup "${root}/schematic" --net GND)
expect_result("lookup without KiCad" error OFF)

# Circuit JSON
compare("circuit" "" inspect_circuit_json
  [=[{"file":"circuit-json/dual-follower.json"}]=]
  inspect --circuit-json "${root}/circuit-json/dual-follower.json")
expect_result("circuit" none ON)
file(WRITE "${root}/no-parts.json" "[]")
compare("circuit without parts" "" inspect_circuit_json
  [=[{"file":"no-parts.json"}]=]
  inspect --circuit-json "${root}/no-parts.json")
expect_result("circuit without parts" error OFF)
file(REMOVE "${root}/no-parts.json")
foreach(name IN ITEMS broken absent invalid-utf8)
  compare("circuit ${name}" "" inspect_circuit_json
    "{\"file\":\"${name}.json\"}"
    inspect --circuit-json "${root}/${name}.json")
  expect_result("circuit ${name}" error OFF)
endforeach()

# Requirements
set(resolved "${root}/requirements/requirements-resolved.json")
set(ambiguous "${root}/requirements/requirements-ambiguous.json")
compare("no measurement" "" check_requirements
  [=[{"file":"requirements/requirements-resolved.json"}]=]
  check requirements "${resolved}")
expect_result("no measurement" incomplete OFF)
foreach(point IN ITEMS nominal worst_case transient)
  expect_open("no measurement" "requirement:PWR-01/${point}" not_checked)
endforeach()
compare("measurement in the limits" "" check_requirements
  [=[{"file":"requirements/requirements-resolved.json","measurements":[{"requirement_id":"PWR-01","point":"nominal","value":5,"unit":"V"},{"requirement_id":"PWR-01","point":"worst_case","value":"5","unit":"V"},{"requirement_id":"PWR-01","point":"transient","value":5.0,"unit":"V"}]}]=]
  check requirements "${resolved}" --measure PWR-01 nominal 5 V
  --measure PWR-01 worst_case 5 V --measure PWR-01 transient 5 V)
expect_result("measurement in the limits" pass ON)
cp_json_assert_eq("${envelope}" "0" "no open item" outstanding_count)
cp_part_find("${envelope}" "measurement claim" unverified_claims -- id
  measurements value caller)
# The file states who answered a question. A pass can rest on this statement.
cp_part_find("${envelope}" "recorded answer" unverified_claims -- id
  recorded_resolution:PWR-01/nominal value "engineer:review-1")
file(WRITE "${root}/none.json"
  "{\"schema\":\"copperline.requirements/1\",\"requirements\":[]}")
compare("file without a requirement" "" check_requirements
  [=[{"file":"none.json"}]=] check requirements "${root}/none.json")
expect_result("file without a requirement" incomplete OFF)
expect_open("file without a requirement" "not_checked:requirements" not_checked)
compare("measurement above the limit" "" check_requirements
  [=[{"file":"requirements/requirements-resolved.json","measurements":[{"requirement_id":"PWR-01","point":"nominal","value":900,"unit":"V"}]}]=]
  check requirements "${resolved}" --measure PWR-01 nominal 900 V)
expect_result("measurement above the limit" fail OFF)
expect_open("measurement above the limit" "requirement:PWR-01/nominal" fail)
compare("ambiguous load" "" check_requirements
  [=[{"file":"requirements/requirements-ambiguous.json"}]=]
  check requirements "${ambiguous}")
expect_result("ambiguous load" incomplete OFF)
expect_open("ambiguous load" "question:PWR-01/nominal/load" question)
compare("some measurements" "" check_requirements
  [=[{"file":"requirements/requirements-resolved.json","measurements":[{"requirement_id":"PWR-01","point":"nominal","value":5,"unit":"V"}]}]=]
  check requirements "${resolved}" --measure PWR-01 nominal 5 V)
expect_result("some measurements" incomplete OFF)
compare("complete failure" "" check_requirements
  [=[{"file":"requirements/requirements-ambiguous.json","resolution":{"requirement_id":"PWR-01","point":"nominal","mode":"peak","source":"brief#load"},"measurements":[{"requirement_id":"PWR-01","point":"nominal","value":9,"unit":"V"}]}]=]
  check requirements "${ambiguous}" --resolve PWR-01 nominal peak "brief#load"
  --measure PWR-01 nominal 9 V)
expect_result("complete failure" fail ON)
compare("resolution" "" check_requirements
  [=[{"file":"requirements/requirements-ambiguous.json","resolution":{"requirement_id":"PWR-01","point":"nominal","mode":"peak","source":"brief#load"}}]=]
  check requirements "${ambiguous}" --resolve PWR-01 nominal peak "brief#load")
compare("resolution of an unknown requirement" "" check_requirements
  [=[{"file":"requirements/requirements-ambiguous.json","resolution":{"requirement_id":"NONE","point":"nominal","mode":"peak","source":"brief#load"}}]=]
  check requirements "${ambiguous}" --resolve NONE nominal peak "brief#load")
compare("partial requirements" "" check_requirements
  [=[{"file":"requirements/requirements-partial.json"}]=]
  check requirements "${root}/requirements/requirements-partial.json")
string(JSON count LENGTH "${out}" validation)
cp_json_assert_type("${out}" "ARRAY" "validation" validation)
if(count EQUAL 0)
  cp_fail("the partial fixture has no validation item")
endif()
foreach(name IN ITEMS broken absent)
  compare("requirements ${name}" "" check_requirements
    "{\"file\":\"${name}.json\"}" check requirements "${root}/${name}.json")
  expect_result("requirements ${name}" error OFF)
endforeach()

# Rails. Each failure, each open result and each limit of the check is an open
# item. The reviewer of a declaration is a claim of the model.
function(expect_rail_items label)
  set(expected 0)
  foreach(name IN ITEMS fail not_checked)
    string(JSON count GET "${out}" counts ${name})
    math(EXPR expected "${expected}+${count}")
  endforeach()
  string(JSON count LENGTH "${out}" not_checked)
  math(EXPR expected "${expected}+${count}")
  cp_json_assert_eq("${envelope}" "${expected}" "${label}: open items"
    outstanding_count)
  expect_open("${label}" "not_checked:transient_response" not_checked)
  cp_part_find("${envelope}" "${label}: reviewer" unverified_claims -- id
    "rail_review:1" value "Fixture reviewer")
endfunction()
foreach(row IN ITEMS
    "nominal|pass|ON|not_checked:thermal|not_checked|thermal"
    "overload|fail|OFF|rail:V3V3/worst_case/continuous|fail|over_capacity"
    "logic-mismatch|fail|ON|logic_high:HOST_TX/worst_case|fail|high_below_threshold"
    "missing-rating|incomplete|OFF|supply:sensors/c_u3/worst_case|not_checked|absolute_maximum_only"
    "back-power|fail|ON|back_power:HOST_TX/worst_case|fail|back_power"
    "sequence|fail|ON|sequence:sensors-before-logic/worst_case|fail|sequence_order")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 name)
  list(GET row 1 verdict)
  list(GET row 2 complete)
  list(GET row 3 id)
  list(GET row 4 state)
  list(GET row 5 reason)
  compare("rails ${name}" "" check_rails
    "{\"model\":\"rails/${name}.rails.json\"}"
    check rails "${root}/rails/${name}.rails.json")
  expect_result("rails ${name}" "${verdict}" "${complete}")
  expect_rail_items("rails ${name}")
  cp_part_find("${envelope}" "rails ${name}" outstanding -- id "${id}"
    state "${state}" reason "${reason}")
endforeach()
foreach(name IN ITEMS broken absent)
  compare("rails ${name}" "" check_rails "{\"model\":\"${name}.json\"}"
    check rails "${root}/${name}.json")
  expect_result("rails ${name}" error OFF)
endforeach()

# Two results with one identifier are an error, also through the server.
file(READ "${root}/rails/nominal.rails.json" text)
string(REPLACE "\"loads\": [" "\"loads\": [{\"id\": \"ldo\", \"components\": [\"c_u1\"], \"pins\": [\"2\"], \"no_load\": \"x\", \"supply\": {\"cases\": [\"nominal\"], \"min\": 0, \"max\": 1, \"unit\": \"V\", \"evidence\": \"x\"}}, "
  text "${text}")
file(WRITE "${root}/rails/repeated.rails.json" "${text}")
compare("rails repeated" "" check_rails
  "{\"model\":\"rails/repeated.rails.json\"}"
  check rails "${root}/rails/repeated.rails.json")
expect_result("rails repeated" error OFF)
cp_json_assert_eq("${out}" "duplicate_result" "rails repeated" error reason)

# The spelling of the path is not a part of a report. The server uses the
# canonical root, and the command line has a root with a link in it, as each
# temporary directory of macOS has. Each tool that reads one file has this rule.
if(NOT WIN32)
  file(CREATE_LINK "${root}" "${base}/linked" RESULT result SYMBOLIC)
  cp_assert_eq("${result}" "0" "a link to the root")
  set(MCP_ROOT "${base}/linked")
  foreach(name IN ITEMS broken absent)
    foreach(row IN ITEMS "check_rails|model|check;rails"
        "check_requirements|file|check;requirements"
        "check_part|record|check;part"
        "inspect_circuit_json|file|inspect;--circuit-json")
      string(REPLACE "|" ";" row "${row}")
      list(GET row 0 tool)
      list(GET row 1 member)
      list(SUBLIST row 2 -1 command)
      compare("linked ${tool} ${name}" "" "${tool}"
        "{\"${member}\":\"${name}.json\"}"
        ${command} "${base}/linked/${name}.json")
      expect_result("linked ${tool} ${name}" error OFF)
    endforeach()
  endforeach()
  foreach(name IN ITEMS nominal overload repeated)
    compare("linked rails ${name}" "" check_rails
      "{\"model\":\"rails/${name}.rails.json\"}"
      check rails "${base}/linked/rails/${name}.rails.json")
  endforeach()
  set(MCP_ROOT "${root}")
  file(REMOVE "${base}/linked")
endif()
file(REMOVE "${root}/rails/repeated.rails.json")

# Part evidence
compare("matched part" "${kicad}" check_part
  [=[{"record":"parts/dual-amplifier.json"}]=]
  check part "${root}/parts/dual-amplifier.json")
expect_result("matched part" pass ON)
expect_part_items("matched part")
expect_basis("matched part" "")
expect_open("matched part" "not_checked:source_document" not_checked)
string(JSON binding GET "${out}" binding)
file(WRITE "${root}/parts/binding.json" "${binding}")
compare("current review" "${kicad}" check_part
  [=[{"record":"parts/dual-amplifier.json","reviewed":"parts/binding.json"}]=]
  check part "${root}/parts/dual-amplifier.json"
  --reviewed "${root}/parts/binding.json")
expect_result("current review" pass ON)
string(JSON digest GET "${binding}" digest)
cp_part_find("${envelope}" "reviewed binding" unverified_claims -- id
  reviewed_binding value "${digest}")
compare("other part for the review" "${kicad}" check_part
  [=[{"record":"parts/resistor.json","reviewed":"parts/binding.json"}]=]
  check part "${root}/parts/resistor.json"
  --reviewed "${root}/parts/binding.json")
expect_result("other part for the review" incomplete OFF)
expect_part_items("other part for the review")
compare("confirmed miss" "${kicad}" check_part
  [=[{"record":"parts/no-stock-symbol.json"}]=]
  check part "${root}/parts/no-stock-symbol.json")
expect_result("confirmed miss" fail ON)
expect_part_items("confirmed miss")
expect_basis("confirmed miss" proved_differences)
cp_part_record(resistor "${root}/parts/incomplete.json"
  "\"manufacturer\"" "\"note\"")
compare("rejected record" "${kicad}" check_part
  [=[{"record":"parts/incomplete.json"}]=]
  check part "${root}/parts/incomplete.json")
cp_part_record(dual-amplifier "${root}/parts/omitted.json"
  "\"revision\": \"A\"" "\"revision\": \"\"")
compare("missing evidence" "${kicad}" check_part
  [=[{"record":"parts/omitted.json"}]=] check part "${root}/parts/omitted.json")
expect_result("missing evidence" incomplete OFF)
expect_part_items("missing evidence")
# No proof rules out a symbol with other pin names.
set(open_edits "CPD100-0603" "ZQ77-1" "\"D\"" "\"D9\"" "Device:D" "Device:D9"
  "\"function\": \"K\"" "\"function\": \"CAT\""
  "\"function\": \"A\"" "\"function\": \"AN\"")
cp_part_record(diode "${root}/parts/open.json" ${open_edits})
compare("open symbols" "${kicad}" check_part
  [=[{"record":"parts/open.json","open_symbols":true}]=]
  check part "${root}/parts/open.json" --open-symbols)
cp_json_assert_type("${out}" "ARRAY" "open symbols" open_symbols symbols)
set(diode_report "${out}")
expect_result("open symbols" incomplete OFF)
expect_part_items("open symbols")
expect_basis("open symbols" "")
compare("part without an installation" "" check_part
  [=[{"record":"parts/resistor.json","open_symbols":false}]=]
  check part "${root}/parts/resistor.json")
expect_result("part without an installation" incomplete OFF)
expect_open("part without an installation" "not_checked:operation" not_checked)
compare("schematic" "${kicad}" check_schematic
  [=[{"project":"schematic","expectation":"accepted.json"}]=]
  check schematic "${root}/schematic" --expect "${root}/accepted.json")
expect_result("schematic" pass ON)
expect_open("schematic" "not_checked:circuit_function" not_checked)
cp_part_find("${envelope}" "schematic claim" unverified_claims -- id expectation)
compare("schematic with a moved pin" "${kicad}" check_schematic
  [=[{"project":"schematic","expectation":"other.json"}]=]
  check schematic "${root}/schematic" --expect "${root}/other.json")
expect_result("schematic with a moved pin" fail ON)
compare("schematic without KiCad" "" check_schematic
  [=[{"project":"schematic","expectation":"accepted.json"}]=]
  check schematic "${root}/schematic" --expect "${root}/accepted.json")
expect_result("schematic without KiCad" error OFF)
compare("absent record" "${kicad}" check_part
  [=[{"record":"parts/absent.json"}]=] check part "${root}/parts/absent.json")
compare("absent review" "${kicad}" check_part
  [=[{"record":"parts/resistor.json","reviewed":"parts/absent.json"}]=]
  check part "${root}/parts/resistor.json"
  --reviewed "${root}/parts/absent.json")

# The reviewer of a record is a claim of the record.
cp_part_record(diode "${root}/parts/rejected.json" ${open_edits})
cp_part_reject("${root}/parts/rejected.json" "${diode_report}" "[]")
compare("reviewed rejection" "${kicad}" check_part
  [=[{"record":"parts/rejected.json"}]=]
  check part "${root}/parts/rejected.json")
cp_part_find("${envelope}" "reviewer claim" unverified_claims -- id
  reviewed_rejection value "R. Example")
expect_part_items("reviewed rejection")
expect_result("reviewed rejection" fail ON)
expect_basis("reviewed rejection" reviewed_rejection)
expect_open("reviewed rejection" "not_checked:reviewed_rejection" not_checked)

# A statement that is not accepted never gives a miss, and says why.
foreach(row IN ITEMS "stale_rejection|synthetic data sheet|other data sheet"
    "contradictory_rejection|\"named_symbols\": []|\"named_symbols\": [\"Device:None\"]")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 code)
  list(GET row 1 from)
  list(GET row 2 to)
  file(READ "${root}/parts/rejected.json" text)
  string(FIND "${text}" "${from}" position)
  if(position EQUAL -1)
    cp_fail("the statement has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  file(WRITE "${root}/parts/refused.json" "${text}")
  compare("${code}" "${kicad}" check_part [=[{"record":"parts/refused.json"}]=]
    check part "${root}/parts/refused.json")
  expect_result("${code}" incomplete OFF)
  expect_part_items("${code}")
  expect_basis("${code}" "")
  expect_open("${code}" "blocker:${code}:ZQ77-1" blocked)
endforeach()

# More open symbols than named_symbols can hold, and a report that is larger
# than the limit. The result keeps the counts and says how to continue.
cp_part_install("${base}/large")
set(library "${base}/large/share/kicad/symbols/Copperline_Large.kicad_sym")
set(symbols "")
foreach(index RANGE 1 1025)
  string(APPEND symbols "(symbol \"L${index}\" (property \"ki_fp_filters\" \"Other*\") (symbol \"L${index}_1_1\" (pin passive line (at 0 0 0) (length 1) (name \"CAT\") (number \"1\")) (pin passive line (at 9 0 0) (length 1) (name \"AN\") (number \"2\"))))\n")
endforeach()
file(WRITE "${library}" "(kicad_symbol_lib (version 20251024) (generator \"case\")\n${symbols})\n")
cp_part_edit("${base}/large/share/kicad/template/sym-lib-table"
  "(version 7)" "(version 7)\n  (lib (name \"Copperline_Large\") (type \"KiCad\") (uri \"\${KICAD10_SYMBOL_DIR}/Copperline_Large.kicad_sym\") (options \"\") (descr \"\"))")
compare("many named symbols" "${base}/large" check_part
  [=[{"record":"parts/rejected.json"}]=]
  check part "${root}/parts/rejected.json")
expect_result("many named symbols" incomplete OFF)
expect_part_items("many named symbols")
expect_open("many named symbols" "blocker:named_rejection_limit:ZQ77-1"
  blocked)
set(open_count "0")
string(JSON open_count GET "${out}" open_symbols count)
set(MCP_OPTIONS --report-limit-bytes 65536)
mcp_one("${base}/large" "large list" check_part
  [=[{"record":"parts/rejected.json","open_symbols":true}]=])
set(MCP_OPTIONS "")
cp_json_assert_on("${envelope}" "large list" report_truncated)
cp_json_assert_type("${envelope}" "NULL" "large list" report)
cp_json_assert_eq("${envelope}" "report_limit" "large list" report_omitted
  reason)
cp_json_assert_type("${envelope}" "NULL" "large list: error" error)
cp_json_assert_eq("${envelope}" "3" "large list: exit status" exit_status)
cp_json_assert_eq("${envelope}" "incomplete" "large list" verdict)
cp_json_assert_eq("${envelope}" "${open_count}" "large list: open symbols"
  open_symbol_count)
expect_open("large list" "blocker:named_rejection_limit:ZQ77-1" blocked)
expect_open("large list" "open_symbols:ZQ77-1" blocked)
string(JSON recovery GET "${envelope}" report_omitted recovery)
cp_assert_match("${recovery}" "without open_symbols" "large list: recovery")
string(JSON large_size GET "${envelope}" report_bytes)
if(large_size LESS 100000)
  cp_fail("the large report has only ${large_size} bytes")
endif()

# The omission of a report changes no verdict: a pass, a failure, an unresolved
# check and an operation that failed.
expect_omission("omitted pass" "${kicad}" check_part
  [=[{"record":"parts/dual-amplifier.json"}]=] pass)
expect_omission("omitted failure" "${kicad}" check_part
  [=[{"record":"parts/no-stock-symbol.json"}]=] fail)
expect_omission("omitted rails" "" check_rails
  [=[{"model":"rails/overload.rails.json"}]=] fail)
expect_omission("omitted unresolved check" "${kicad}" check_part
  [=[{"record":"parts/open.json"}]=] incomplete)
set(entries "{}")
foreach(index RANGE 10 40)
  string(APPEND entries ",{\"id\":\"REQUIREMENT-WITH-LONG-NAME-${index}\"}")
endforeach()
file(WRITE "${root}/none.json"
  "{\"schema\":\"copperline.requirements/1\",\"requirements\":[${entries}]}")
expect_omission("omitted error" "" check_requirements
  [=[{"file":"none.json"}]=] error)

# One server process keeps no state between operations.
set(calls "")
set(index 0)
foreach(repeat IN ITEMS 1 2)
  foreach(call IN ITEMS
      [=[inspect_part|{"project":"project","reference":"R1"}]=]
      [=[check_part|{"record":"parts/omitted.json"}]=]
      [=[check_part|{"record":"parts/dual-amplifier.json","open_symbols":true}]=]
      [=[inspect_circuit_json|{"file":"circuit-json/dual-follower.json"}]=]
      [=[check_requirements|{"file":"requirements/requirements-ambiguous.json"}]=]
      [=[check_requirements|{"file":"absent.json"}]=]
      [=[inspect_net|{"project":"recorded","name":"NONE"}]=])
    string(FIND "${call}" "|" bar)
    string(SUBSTRING "${call}" 0 ${bar} tool)
    math(EXPR bar "${bar}+1")
    string(SUBSTRING "${call}" ${bar} -1 arguments)
    math(EXPR index "${index}+1")
    mcp_call(line "${index}" "${tool}" "${arguments}")
    string(APPEND calls "${line}\n")
  endforeach()
endforeach()
mcp_held_session("${kicad}" 14 "${calls}")
cp_assert_eq("${session_result}" "0;0" "one session: ${session_err}")
set(rest "${session_out}")
foreach(index RANGE 1 14)
  string(FIND "${rest}" "\n" end)
  string(SUBSTRING "${rest}" 0 ${end} line_${index})
  math(EXPR end "${end}+1")
  string(SUBSTRING "${rest}" ${end} -1 rest)
endforeach()
cp_assert_eq("${rest}" "" "14 answers")
foreach(index RANGE 1 7)
  math(EXPR again "${index}+7")
  string(REPLACE "\"id\":${index},\"result\"" "\"id\":${again},\"result\""
    expected "${line_${index}}")
  if(NOT "${expected}" STREQUAL "${line_${again}}")
    cp_fail("call ${again} differs from call ${index}:\n${expected}\n${line_${again}}")
  endif()
endforeach()

# The second round of a warm session has the same reports and starts no KiCad.
# With full, an earlier result has no effect. Other operations between them do
# not change the kept project.
set(others
  [=[inspect_project|{"project":"project"}]=]
  [=[check_part|{"record":"parts/dual-amplifier.json"}]=]
  [=[check_requirements|{"file":"requirements/requirements-ambiguous.json"}]=]
  [=[inspect_circuit_json|{"file":"circuit-json/dual-follower.json"}]=])
set(calls "")
set(index 0)
foreach(option IN ITEMS "" "" ",\"full\":true")
  foreach(call IN ITEMS
      [=[lookup_net|{"project":"schematic","name":"GND"]=]
      [=[preview_value|{"project":"schematic","sheet":"bias.kicad_sch","reference":"R302","value":"47k"]=]
      [=[preview_block|{"project":"schematic","sheet":"bias.kicad_sch","reference":"R302"]=])
    string(FIND "${call}" "|" bar)
    string(SUBSTRING "${call}" 0 ${bar} tool)
    math(EXPR bar "${bar}+1")
    string(SUBSTRING "${call}" ${bar} -1 arguments)
    math(EXPR index "${index}+1")
    mcp_call(line "${index}" "${tool}" "${arguments}${option}}")
    string(APPEND calls "${line}\n")
    if(index GREATER 2 AND index LESS 7)
      list(POP_FRONT others other)
      string(REPLACE "|" ";" other "${other}")
      list(GET other 0 tool)
      list(GET other 1 arguments)
      mcp_call(line "10${index}" "${tool}" "${arguments}")
      string(APPEND calls "${line}\n")
    endif()
  endforeach()
endforeach()
mcp_held_session("${kicad}" 13 "${calls}")
cp_assert_eq("${session_result}" "0;0" "warm session: ${session_err}")
set(rest "${session_out}")
set(index 0)
foreach(answer RANGE 1 13)
  string(FIND "${rest}" "\n" end)
  string(SUBSTRING "${rest}" 0 ${end} line)
  math(EXPR end "${end}+1")
  string(SUBSTRING "${rest}" ${end} -1 rest)
  string(JSON id GET "${line}" id)
  if(id GREATER 100)
    string(JSON other GET "${line}" result structuredContent report)
    cp_assert_match("${other}" "schema" "other operation ${id}")
    continue()
  endif()
  math(EXPR index "${index}+1")
  cp_assert_eq("${id}" "${index}" "order of the answers")
  string(JSON report_${index} GET "${line}" result structuredContent report)
  string(JSON work GET "${line}" result structuredContent session)
  cp_json_get(processes error "${work}" kicad_processes)
  cp_json_get(parsed error "${work}" files_parsed)
  cp_json_get(full error "${work}" full)
  # A new or full session reads both sheets and asks KiCad for its version. An
  # edit reads its own sheet again.
  if(index EQUAL 1 OR index GREATER 6)
    if(processes EQUAL 0 OR parsed LESS 2)
      cp_fail("call ${index} used an earlier result: ${work}")
    endif()
  elseif(NOT processes EQUAL 0 OR parsed GREATER 1)
    cp_fail("call ${index} is not warm: ${work}")
  endif()
  if((full AND index LESS 7) OR (NOT full AND index GREATER 6))
    cp_fail("call ${index}: full is ${full}")
  endif()
  if(index GREATER 3)
    math(EXPR first "${index}-3")
    if(NOT "${report_${index}}" STREQUAL "${report_${first}}")
      cp_fail("call ${index} differs from call ${first}")
    endif()
  endif()
endforeach()
cp_assert_eq("${rest}" "" "13 answers")
cp_assert_eq("${index}" "9" "answers of the session")

set(compare_expected 63)
if(NOT WIN32)
  set(compare_expected 74)
endif()
if(NOT compare_count EQUAL compare_expected)
  cp_fail("only ${compare_count} operations were compared")
endif()
cp_snapshot("${kicad}" kicad_after)
cp_assert_unchanged("${kicad_before}" "${kicad_after}" "installation")
file(REMOVE "${root}/none.json")
foreach(name IN ITEMS binding incomplete omitted open rejected refused)
  file(REMOVE "${root}/parts/${name}.json")
endforeach()
cp_snapshot("${root}" root_after)
cp_assert_unchanged("${root_before}" "${root_after}" "server root")
message(STATUS "PASS installed_mcp (${compare_count} operations)")
