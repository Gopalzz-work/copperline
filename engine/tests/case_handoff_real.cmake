# Ticket #27 with the real KiCad, ngspice and OpenModelica on fixtures/panel. PART
# selects one of four independent parts:
#   complete  the brief to the package, its offline replay, MCP, an edit, and an
#             interrupted copy
#   edited    a person changed a value and the class of a net
#   blocked   an old stock response, a failed simulation and a missing model
#   upgrade   K1 to K4: from EARLIER_KICAD_CLI to the pinned KiCad
# No part gives an approval. That is for a person: see docs/release-review.md.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
# No step uses a stub.
set(STUB_EXE none)
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/review_helpers.cmake" NO_POLICY_SCOPE)
foreach(required CLI FAULT_CLI REAL_KICAD_CLI REAL_KICAD_SHARE REAL_NGSPICE
    REAL_OMC PART)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(CP_RUN_TIMEOUT 400)
set(base "${WORK}/handoff-real-${PART}")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
set(panel "${FIXTURES}/panel")
set(source "${base}/new/source")
set(package "${base}/new/handoff")

# Only the four programs of the workflow. Each proxy names a closed port, so a
# program that uses a network fails.
set(no_network "http_proxy=http://127.0.0.1:9" "https_proxy=http://127.0.0.1:9"
  "HTTPS_PROXY=http://127.0.0.1:9" "ALL_PROXY=http://127.0.0.1:9")
set(real "${CMAKE_COMMAND}" -E env ${no_network} "KICAD_CLI=${REAL_KICAD_CLI}"
  "KICAD_SHARE=${REAL_KICAD_SHARE}" "COPPERLINE_KICAD_TIMEOUT_MS=60000"
  "COPPERLINE_NGSPICE=${REAL_NGSPICE}" "COPPERLINE_OMC=${REAL_OMC}")
# Without KiCad and without a simulator.
set(alone "${CMAKE_COMMAND}" -E env ${no_network} "PATH=${base}/empty"
  "ProgramFiles=${base}/empty" "KICAD_CLI=${base}/none" "KICAD_SHARE="
  "COPPERLINE_NGSPICE=${base}/none" "COPPERLINE_OMC=${base}/none")

function(run environment label status)
  cp_run("${base}/cwd" out err result ${${environment}} "${CLI}" ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(expect_list label list value)
  string(JSON found GET "${out}" ${list})
  string(FIND "${found}" "\"${value}\"" at)
  if(at EQUAL -1)
    cp_fail("${label}: ${value} is not in ${list}: ${out}")
  endif()
endfunction()

# The script of the example, as a person runs it.
function(make_package label good directory)
  file(REMOVE_RECURSE "${base}/new")
  cp_run("${base}/cwd" out err result ${real} "${CMAKE_COMMAND}" "-DCLI=${CLI}"
    "-DOUTPUT=${base}/new" ${ARGN} -P "${directory}/package.cmake")
  if(good AND NOT result EQUAL 0)
    cp_fail("${label}: ${result} ${out} ${err}")
  elseif(NOT good AND result EQUAL 0)
    cp_fail("${label}: the package has no error")
  endif()
  if(NOT EXISTS "${base}/new/handoff.json")
    cp_fail("${label}: no report: ${out} ${err}")
  endif()
  file(READ "${base}/new/handoff.json" out)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The package has each part of the acceptance criteria.
function(expect_complete label)
  cp_json_assert_on("${out}" "${label}" ok)
  cp_json_assert_on("${out}" "${label}" complete)
  cp_json_assert_eq("${out}" "draft" "${label}" authority)
  cp_json_assert_eq("${out}" "draft" "${label}" mark)
  string(JSON manifest GET "${out}" manifest)
  file(READ "${package}/handoff.json" list)
  cp_json_assert_eq("${list}" "${manifest}" "${label}: manifest" manifest)
  foreach(name IN ITEMS HANDOFF.html DRAFT-NOT-APPROVED.txt
      requirements-matrix.csv panel.review.json requirements.json
      panel/panel.kicad_pro panel/panel.kicad_sch panel/power.kicad_sch
      panel/channel.kicad_sch panel/panel.kicad_dru panel/sym-lib-table
      panel/Copperline_Local.kicad_sym panel/copperline-toolchain.json
      bom/bom.csv bom/test-points.csv drawings/index.html
      drawings/drawings/sheet-06.svg parts/regulator.json assumptions.md
      bench-procedure.md evidence/schematic-check.json evidence/rails.json
      evidence/stress.json evidence/stock.json evidence/circuit/report.json
      evidence/system/report.json evidence/constraints.json)
    if(NOT EXISTS "${package}/${name}")
      cp_fail("${label}: the package has no ${name}")
    endif()
  endforeach()
  run(alone "${label}: check" 0 check handoff "${package}")
  cp_json_assert_eq("${out}" "${manifest}" "${label}: check" manifest)
  cp_json_assert_eq("${out}" "0" "${label}: check" problem_count)
  run(alone "${label}: gate" 3 check handoff "${package}" --require approved)
  cp_json_assert_eq("${out}" "not_approved" "${label}: gate" error reason)
  set(manifest "${manifest}" PARENT_SCOPE)
endfunction()

# The copy of the example gets another soft start of the regulator, in ms.
function(set_soft_start value)
  file(READ "${base}/panel/panel.scenario.json" text)
  string(REPLACE "\"name\": \"tSoft\", \"value\": 1.5"
    "\"name\": \"tSoft\", \"value\": ${value}" changed "${text}")
  if(changed STREQUAL text)
    cp_fail("the scenario has no soft start to change")
  endif()
  file(WRITE "${base}/panel/panel.scenario.json" "${changed}")
endfunction()

if(PART STREQUAL "complete")
  make_package("complete" ON "${panel}")
  expect_complete("complete")
  file(READ "${package}/requirements-matrix.csv" matrix)
  string(REGEX MATCHALL "\n[^\n]*pass" passed "${matrix}")
  list(LENGTH passed count)
  cp_assert_eq("${count}" "13" "rows with a result:\n${matrix}")

  if(NOT "${KEEP}" STREQUAL "")
    file(REMOVE_RECURSE "${KEEP}")
    file(COPY "${package}/" DESTINATION "${KEEP}")
  endif()

  # The package alone, at another place, without KiCad, a simulator or a
  # network, gives the same bytes again.
  file(REMOVE_RECURSE "${base}/moved")
  file(COPY "${package}/" DESTINATION "${base}/moved")
  cp_snapshot("${base}/moved" before)
  foreach(name IN ITEMS rails stress stock)
    set(input "panel.${name}.json")
    set(options "")
    if(name STREQUAL "stock")
      set(input stock-request.json)
      set(options --response stock-response.json --max-age-hours 2
        --as-of 2026-12-23T13:00:00Z)
    endif()
    cp_run("${base}/moved" out err result ${alone} "${CLI}" check ${name}
      ${input} ${options})
    cp_assert_eq("${result}" "0" "offline ${name}: ${err} ${out}")
    file(READ "${base}/moved/evidence/${name}.json" recorded)
    string(REPLACE "${source}" "${base}/moved" recorded "${recorded}")
    cp_assert_eq("${out}" "${recorded}" "offline ${name}")
  endforeach()
  cp_snapshot("${base}/moved" after)
  cp_assert_unchanged("${before}" "${after}" "offline replay")

  # A report is old after a change of each file that it was made from.
  foreach(change IN ITEMS "panel.constraints.json|constraints"
      "process.profile.json|constraints" "panel.rails.json|rail-check"
      "panel.stress.json|stress-check" "panel.circuit.json|expectation"
      "evidence/expectation.json|schematic-check"
      "panel.review-facts.json|drawings" "requirements.json|rail-check"
      "panel.scenario.json|system-simulation" "panel.bench.json|circuit-simulation"
      "panel.plan.json|expectation" "parts/lamp.json|expectation"
      "models/amplifier.lib|circuit-simulation"
      "models/PanelRails.mo|system-simulation")
    string(REPLACE "|" ";" change "${change}")
    list(GET change 0 name)
    list(GET change 1 id)
    file(READ "${base}/moved/${name}" text)
    file(APPEND "${base}/moved/${name}" "\n")
    file(REMOVE_RECURSE "${base}/old")
    run(alone "changed ${name}" 3 generate handoff
      "${base}/moved/panel.review.json" --output "${base}/old")
    expect_list("changed ${name}" "blocking;inputs" "${id}")
    file(WRITE "${base}/moved/${name}" "${text}")
  endforeach()

  # The MCP server gives the reports of the command line for the package.
  function(mcp_environment out install)
    set(${out} ${real} PARENT_SCOPE)
  endfunction()
  set(MCP_ROOT "${package}")
  function(compare label tool verdict arguments)
    mcp_one("" "${label}" "${tool}" "${arguments}")
    cp_json_assert_eq("${envelope}" "${verdict}" "${label}" verdict)
    cp_json_assert_on("${envelope}" "${label}" complete)
    run(real "${label}" 0 ${ARGN})
    string(REGEX REPLACE "\n$" "" report "${out}")
    string(FIND "${answer}" "\"report\":${report}}" at)
    if(at EQUAL -1)
      cp_fail("${label}: the reports differ:\n${out}\n${answer}")
    endif()
  endfunction()
  compare("project" inspect_project none "{\"project\":\"panel\"}"
    inspect "${package}/panel")
  compare("part" inspect_part none
    "{\"project\":\"panel\",\"reference\":\"U3\"}"
    inspect "${package}/panel" --part U3)
  compare("net" inspect_net none "{\"project\":\"panel\",\"name\":\"V3V3\"}"
    inspect "${package}/panel" --net V3V3)
  compare("rails" check_rails pass "{\"model\":\"panel.rails.json\"}"
    check rails "${package}/panel.rails.json")
  compare("schematic" check_schematic pass
    "{\"project\":\"panel\",\"expectation\":\"evidence/expectation.json\"}"
    check schematic "${package}/panel" --expect
    "${package}/evidence/expectation.json")

  # A copy that stops leaves no package, and the next copy is refused until a
  # person looked at the files that are left.
  foreach(stop IN ITEMS 1 100)
    cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
      "COPPERLINE_TEST_HANDOFF_STOP=${stop}" "${FAULT_CLI}" generate handoff
      "${source}/panel.review.json" --output "${base}/stopped")
    cp_assert_eq("${result}" "9" "stop after ${stop}")
    cp_assert_absent("${base}/stopped" "stop after ${stop}")
    run(alone "after a stop" 2 generate handoff "${source}/panel.review.json"
      --output "${base}/stopped")
    cp_json_assert_eq("${out}" "staging_exists" "after a stop" error reason)
    run(alone "left files" 3 check handoff "${base}/stopped.copperline-stage")
    file(REMOVE_RECURSE "${base}/stopped.copperline-stage")
  endforeach()
  run(alone "again" 0 generate handoff "${source}/panel.review.json"
    --output "${base}/stopped")
  cp_json_assert_eq("${out}" "${manifest}" "again" manifest)

  # One value in one sheet: a preview, the apply, and the undo. The package of
  # the old design is not the package of the new one.
  cp_review_decide("${source}/panel.review.json" approve parts assumptions
    schematic)
  file(GLOB sheets RELATIVE "${source}/panel" "${source}/panel/*.kicad_sch")
  foreach(name IN LISTS sheets)
    file(SHA256 "${source}/panel/${name}" "old_${name}")
  endforeach()
  run(alone "decisions" 3 review "${source}/panel.review.json" --require
    approved)
  cp_json_assert_eq("${out}" "no_proof" "decisions" refused 0 refused_reason)
  cp_json_assert_eq("${out}" "pending" "decisions" items 2 state)
  run(real "edit" 0 eval "${source}/panel" --edit-sheet control.kicad_sch
    --edit-ref R6 --edit-value 1k2)
  string(JSON digest GET "${out}" digest)
  run(real "apply" 0 eval "${source}/panel" --apply "${digest}")
  cp_json_assert_eq("${out}" "applied" "apply" state)
  foreach(name IN LISTS sheets)
    file(SHA256 "${source}/panel/${name}" hash)
    if(name STREQUAL "control.kicad_sch" AND hash STREQUAL "${old_${name}}")
      cp_fail("the edit did not change ${name}")
    elseif(NOT name STREQUAL "control.kicad_sch")
      cp_assert_eq("${hash}" "${old_${name}}" "edit: ${name}")
    endif()
  endforeach()
  run(alone "changed design" 3 generate handoff "${source}/panel.review.json"
    --output "${base}/changed")
  cp_json_assert_eq("${out}" "incomplete_handoff" "changed design" error reason)
  foreach(id IN ITEMS bom drawings test-points schematic-check
      constraints circuit-simulation)
    expect_list("changed design" "blocking;inputs" "${id}")
  endforeach()
  expect_list("changed design" "blocking;rows"
    "MON-01/worst_case/ngspice:monitor-a")
  # A record without a signature is not an approval, before and after the edit.
  # unit_handoff has the approval of a person for an earlier revision.
  run(alone "old approval" 3 review "${source}/panel.review.json" --require
    approved)
  cp_json_assert_eq("${out}" "pending" "old approval" items 2 state)
  cp_json_assert_eq("${out}" "no_proof" "old approval" refused 0 refused_reason)
  run(real "undo" 0 tx "${source}/panel" --checkpoint 0001)
  string(JSON next GET "${out}" next)
  string(REGEX MATCH "--recover ([0-9a-f]+)" found "${next}")
  run(real "undo" 0 tx "${source}/panel" --checkpoint 0001 --recover
    "${CMAKE_MATCH_1}")
  run(alone "after the undo" 0 generate handoff "${source}/panel.review.json"
    --output "${base}/undone")
  cp_json_assert_eq("${out}" "${manifest}" "after the undo" manifest)
  # The undo opened each decision again, so no old decision applies.
  run(alone "reopened" 3 review "${source}/panel.review.json" --require approved)
  foreach(i RANGE 2)
    cp_json_assert_eq("${out}" "pending" "after the undo" items ${i} state)
  endforeach()
elseif(PART STREQUAL "blocked")
  # Three days after the stock response, with a slow regulator, and with a wrong
  # fact about a connector.
  file(COPY "${panel}/" DESTINATION "${base}/panel")
  file(READ "${base}/panel/panel.review-facts.json" text)
  string(REPLACE "\"net\": \"HOST_TX\"" "\"net\": \"VIN\"" changed "${text}")
  if(changed STREQUAL text)
    cp_fail("the facts have no HOST_TX to change")
  endif()
  file(WRITE "${base}/panel/panel.review-facts.json" "${changed}")
  set_soft_start(9)
  make_package("blocked" OFF "${base}/panel" -DAS_OF=2026-12-26T12:00:00Z)
  cp_json_assert_off("${out}" "blocked" ok)
  cp_json_assert_off("${out}" "blocked" complete)
  cp_json_assert_eq("${out}" "incomplete_handoff" "blocked" error reason)
  string(JSON count LENGTH "${out}" blocking rows)
  cp_assert_eq("${count}" "2" "blocked: rows ${out}")
  # The simulation gave a result, so its row blocks and not its report. The
  # drawings are there, and they have an error.
  expect_list("blocked" "blocking;inputs" drawings)
  string(JSON count LENGTH "${out}" blocking inputs)
  cp_assert_eq("${count}" "1" "blocked: inputs ${out}")
  file(READ "${source}/drawings/drawings.json" text)
  cp_json_assert_eq("${text}" "errors" "blocked: drawings" result)
  expect_list("blocked" "blocking;rows" "SUP-01/nominal/copperline:check-stock")
  expect_list("blocked" "blocking;rows" "SEQ-01/nominal/openmodelica:start")
  file(READ "${source}/evidence/stock.json" text)
  cp_json_assert_eq("${text}" "stale" "old stock" response freshness)
  run(alone "blocked: check" 3 check handoff "${package}")
  cp_json_assert_eq("${out}" "incomplete_handoff" "blocked: check" error reason)
  run(alone "blocked: gate" 3 generate handoff "${source}/panel.review.json"
    --output "${base}/gate" --require approved)
  cp_assert_absent("${base}/gate" "blocked: gate")
  # A decision on an incomplete revision is not possible, and no option of a
  # command is an approval.
  string(JSON manifest GET "${out}" manifest)
  run(alone "blocked: approve" 3 review "${source}/panel.review.json" --approve
    all --manifest "${manifest}" --person agent --reason "Looks good")
  cp_json_assert_eq("${out}" "approval_blocked" "blocked: approve" error reason)
  cp_json_assert_off("${out}" "blocked: approve" ok)
  cp_assert_absent("${source}/panel.decisions" "blocked: approve")

  # Without its model, the simulation has no result, and there is no package.
  file(REMOVE "${source}/models/amplifier.lib")
  cp_run("${source}" out err result ${real} "${CLI}" simulate circuit panel
    --bench panel.bench.json --requirements requirements.json --output none)
  if(result EQUAL 0)
    cp_fail("a simulation without its model passed: ${out}")
  endif()
  cp_json_assert_off("${out}" "missing model" ok)
  run(alone "missing model" 2 generate handoff "${source}/panel.review.json"
    --output "${base}/none")
  cp_json_assert_eq("${out}" "missing_input" "missing model" error reason)
  cp_assert_absent("${base}/none" "missing model")
elseif(PART STREQUAL "edited")
  # A person changed one value and the class of one net. No requirement names them, and
  # the package is still not complete. Also, the end of the soft start can be
  # before or after its limit. The engine then gives a value and no result.
  run(real "project" 0 generate schematic "${panel}/panel.plan.json" --output
    "${base}/person")
  run(real "rules" 0 generate constraints "${panel}/panel.constraints.json"
    --project "${base}/person" --output "${base}/rules")
  file(COPY "${base}/person/" DESTINATION "${base}/first")
  file(COPY "${base}/rules/panel.kicad_pro" "${base}/rules/panel.kicad_dru"
    DESTINATION "${base}/person")
  file(READ "${base}/person/control.kicad_sch" text)
  string(REPLACE "\"Value\" \"1k\"" "\"Value\" \"1k2\"" changed "${text}")
  if(changed STREQUAL text)
    cp_fail("the sheet has no resistor of 1k")
  endif()
  file(WRITE "${base}/person/control.kicad_sch" "${changed}")

  # Each calculated rule, and what KiCad can add when it writes the file.
  include("${panel}/same-rules.cmake")
  file(READ "${base}/rules/panel.kicad_pro" rules)
  file(MAKE_DIRECTORY "${base}/other")
  function(rules_are label expected)
    file(COPY "${base}/rules/panel.kicad_dru" DESTINATION "${base}/other")
    string(JSON text SET "${rules}" ${ARGN})
    file(WRITE "${base}/other/panel.kicad_pro" "${text}")
    same_rules("${base}/rules" "${base}/other")
    cp_assert_eq("${rules_differ}" "${expected}" "rules: ${label}")
    set(changed "${text}" PARENT_SCOPE)
  endfunction()
  rules_are("more members" "" net_settings classes 1 tuning_profile "\"x\"")
  rules_are("more limits" "" board design_settings rules min_text_height "0.8")
  rules_are("empty assignments" "" net_settings netclass_assignments "{}")
  rules_are("board limit" "board limit min_clearance" board design_settings
    rules min_clearance "0")
  rules_are("no limits" "board limit min_clearance" board design_settings
    rules "{}")
  rules_are("assignment" netclass_assignments net_settings
    netclass_assignments "{\"/V5\": [\"Default\"]}")
  rules_are("patterns" netclass_patterns net_settings netclass_patterns "[]")
  rules_are("no classes" classes net_settings classes "[]")
  rules_are("other class" "net class POWER: bus_width" net_settings classes 1
    name "\"P\"")
  rules_are("net class" "net class POWER: clearance" net_settings classes 1
    clearance "0.05")
  file(APPEND "${base}/other/panel.kicad_dru" "\n")
  same_rules("${base}/rules" "${base}/other")
  cp_assert_eq("${rules_differ}" "panel.kicad_dru" "custom rules")
  file(REMOVE "${base}/other/panel.kicad_dru")
  same_rules("${base}/rules" "${base}/other")
  cp_assert_eq("${rules_differ}" "panel.kicad_dru" "no custom rules")

  # The class of a net also depends on the sheets. Each case changes one text.
  function(sheets_are label expected file old new)
    file(REMOVE_RECURSE "${base}/sheets" "${base}/calculated")
    file(COPY "${base}/first/" DESTINATION "${base}/sheets")
    file(COPY "${base}/rules/panel.kicad_pro" "${base}/rules/panel.kicad_dru"
      DESTINATION "${base}/sheets")
    file(READ "${base}/sheets/${file}" text)
    string(REPLACE "${old}" "${new}" changed "${text}")
    if(changed STREQUAL text AND NOT old STREQUAL new)
      cp_fail("sheets: ${label}: no change")
    endif()
    file(WRITE "${base}/sheets/${file}" "${changed}")
    cp_snapshot("${base}/sheets" before)
    rules_of_sheets("${CLI}" "${panel}/panel.constraints.json" "${base}/first"
      "${base}/sheets" "${base}/calculated")
    cp_snapshot("${base}/sheets" after)
    cp_assert_unchanged("${before}" "${after}" "sheets: ${label}")
    cp_assert_eq("${rules_differ}" "${expected}" "sheets: ${label}")
    cp_json_assert_eq("${rules_report}" "generate_constraints"
      "sheets: ${label}" operation)
    set(rules_report "${rules_report}" PARENT_SCOPE)
  endfunction()
  set(effects "(effects (font (size 1.27 1.27)))")
  set(id "11111111-2222-4333-8444-55555555555")
  set(class "(property \"Netclass\" \"POWER\" (at 42 55 0) ${effects})")
  set(knob "(label \"KNOB_A\"")
  sheets_are("same" "" control.kicad_sch "" "")
  cp_json_assert_on("${rules_report}" "sheets: same" ok)
  sheets_are("text" "" control.kicad_sch "\t(hierarchical_label \"LEVEL_A\""
    "\t(text \"Seen\" (at 20 20 0) ${effects} (uuid \"${id}1\"))\n\t(hierarchical_label \"LEVEL_A\"")
  cp_json_assert_on("${rules_report}" "sheets: text" ok)
  sheets_are("name of a sheet" netclass_patterns panel.kicad_sch
    "\"CONTROL\"" "\"UI\"")
  sheets_are("name of a net" netclass_patterns control.kicad_sch "${knob}"
    "(label \"KNOB_X\"")
  sheets_are("directive" net_class_in_sheet control.kicad_sch
    "\t(hierarchical_label \"LEVEL_A\""
    "\t(netclass_flag \"\" (length 2.54) (shape round) (at 40.64 55.88 0) ${effects} (uuid \"${id}2\") ${class})\n\t(hierarchical_label \"LEVEL_A\"")
  cp_json_assert_off("${rules_report}" "sheets: directive" ok)
  sheets_are("field of a label" net_class_in_sheet control.kicad_sch "${knob}"
    "${knob} ${class}")
  cp_json_assert_off("${rules_report}" "sheets: field of a label" ok)

  # The project files of the person have the calculated rules. Only the sheet has
  # another class.
  file(READ "${base}/person/control.kicad_sch" text)
  string(REPLACE "${knob}" "${knob} ${class}" text "${text}")
  file(WRITE "${base}/person/control.kicad_sch" "${text}")
  file(COPY "${panel}/" DESTINATION "${base}/panel")
  set_soft_start(5.70)
  make_package("edited" OFF "${base}/panel" "-DPROJECT=${base}/person")
  cp_json_assert_eq("${out}" "incomplete_handoff" "edited" error reason)
  cp_json_assert_off("${out}" "edited" complete)
  expect_list("edited" "blocking;inputs" schematic-check)
  expect_list("edited" "blocking;inputs" constraints)
  file(READ "${source}/evidence/constraints.json" text)
  cp_json_assert_eq("${text}" "net_class_in_sheet" "edited: rules" error reason)
  expect_list("edited" "blocking;inputs" system-simulation)
  string(JSON count LENGTH "${out}" blocking inputs)
  cp_assert_eq("${count}" "3" "edited: inputs ${out}")
  expect_list("edited" "blocking;rows" "SEQ-01/nominal/openmodelica:start")
  string(JSON count LENGTH "${out}" blocking rows)
  cp_assert_eq("${count}" "1" "edited: rows ${out}")
  file(READ "${source}/evidence/system/report.json" text)
  cp_json_assert_eq("${text}" "incomplete" "uncertain result" verdict)
  cp_json_assert_eq("${text}" "insufficient_resolution" "uncertain result"
    tests 0 runs 1 reason)
  cp_json_assert_eq("${text}" "5" "uncertain result" tests 0 runs 1 measured
    value)
  file(READ "${package}/HANDOFF.html" text)
  cp_assert_match("${text}"
    "evidence/schematic-check.json: this check did not pass" "edited: page")
  run(alone "edited: check" 3 check handoff "${package}")
elseif(PART STREQUAL "upgrade")
  if(NOT DEFINED EARLIER_KICAD_CLI OR "${EARLIER_KICAD_CLI}" STREQUAL "")
    message(FATAL_ERROR "EARLIER_KICAD_CLI is required")
  endif()
  include("${SCRIPTS}/case_handoff_upgrade.cmake" NO_POLICY_SCOPE)
else()
  message(FATAL_ERROR "Unknown PART: ${PART}")
endif()
message(STATUS "PASS real_handoff_${PART}")
