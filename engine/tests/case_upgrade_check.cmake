# Ticket #16 without KiCad: a project before and after an upgrade. The target has
# its own answers of the stub.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/upgrade-check")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)

# The project records the build of the stub, with the libraries of the fixture.
function(record_toolchain)
  file(READ "${FIXTURES}/toolchain-recorded.json" text)
  string(REPLACE "10.0.8" "10.0.9" text "${text}")
  string(REPLACE "e432beac2668303194ba2040274f9e5efe773fc0"
    "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3" text "${text}")
  file(WRITE "${base}/project/copperline-toolchain.json" "${text}")
endfunction()

# A project with the record of this KiCad.
function(fresh_recorded)
  fresh()
  record_toolchain()
endfunction()

function(fresh_pair)
  fresh_recorded()
  file(COPY "${base}/project/" DESTINATION "${base}/target")
  answer(netlist.xml target-netlist.xml)
  answer(rules.json target-rules.json)
  answer(drawings.txt target-drawings)
endfunction()

# The next step is one sentence with a command, in the report and the summary.
function(next_step label command)
  string(JSON step GET "${out}" adoption next_step)
  string(JSON summary GET "${out}" summary)
  cp_assert_match("${step}" "${command}" "${label}: next step")
  string(FIND "${summary}" "Next step: ${step}" at)
  if(at EQUAL -1)
    cp_fail("${label}: the summary has no next step: ${summary}")
  endif()
endfunction()

# Change the text of the second unit of U1 in the target.
function(second_unit from to)
  set(file "${base}/target/dual-follower.kicad_sch")
  file(READ "${file}" text)
  string(FIND "${text}" "(unit 2)" at)
  if(at EQUAL -1)
    cp_fail("the fixture has no second unit")
  endif()
  string(SUBSTRING "${text}" 0 ${at} head)
  string(SUBSTRING "${text}" ${at} -1 tail)
  string(FIND "${tail}" "${from}" found)
  if(found EQUAL -1)
    cp_fail("the second unit has no text ${from}")
  endif()
  string(SUBSTRING "${tail}" 0 ${found} middle)
  string(LENGTH "${from}" length)
  math(EXPR found "${found} + ${length}")
  string(SUBSTRING "${tail}" ${found} -1 rest)
  file(WRITE "${file}" "${head}${middle}${to}${rest}")
endfunction()

# The verdict, the state of the adoption and the exit status.
function(upgrade label status verdict state)
  cp_snapshot("${base}/project" before)
  copperline("${label}" "${status}" check upgrade "${base}/project" ${ARGN})
  cp_snapshot("${base}/project" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" verdict)
  cp_json_assert_eq("${out}" "${state}" "${label}: adoption" adoption state)
  cp_json_assert_on("${out}" "${label}: complete" complete)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# No change. The answer has one line for the confirmation.
fresh_recorded()
cp_beside_old("check upgrade" 0 check upgrade "${base}/project")
upgrade("same" 0 no_design_change ready_for_confirmation)
cp_json_assert_eq("${out}" "recorded_toolchain" "same" adoption source_basis)
string(JSON summary GET "${out}" summary)
cp_assert_match("${summary}" "^No design change. 3 sheets, 5 parts and 16 pins compared. 0 blocking differences." "same")
foreach(i RANGE 10)
  cp_json_assert_eq("${out}" "pass" "same: check ${i}" checks ${i} result)
endforeach()
cp_json_assert_eq("${out}" "not_applicable" "same: board" checks 11 result)
string(JSON kind TYPE "${out}" adoption next_step)
cp_assert_eq("${kind}" "NULL" "same: next step")

# A board is not a part of the result, and the report says so.
file(TOUCH "${base}/project/dual-follower.kicad_pcb")
upgrade("board" 0 no_design_change ready_for_confirmation)
cp_json_assert_eq("${out}" "not_checked" "board" checks 11 result)
cp_json_assert_eq("${out}" "board_parity" "board" not_checked 0 code)
string(JSON summary GET "${out}" summary)
cp_assert_match("${summary}" "The board was not compared.$" "board")
file(REMOVE "${base}/project/dual-follower.kicad_pcb")

# Without a record, current formats do not say which KiCad wrote the project.
fresh()
upgrade("no record, no evidence" 3 inspection_only blocked)
cp_json_assert_eq("${out}" "none" "no record, no evidence" adoption source_basis)
cp_json_assert_eq("${out}" "no_recorded_toolchain" "no record, no evidence"
  adoption evidence_problem)
next_step("no record, no evidence"
  "^Run 'copperline roundtrip <project> --copy <new-directory> --toolchain-only'")
fresh_recorded()

# An installation that the machine setting excludes is only shown. One operation
# starts it two times, for its version and its commit.
if(UNIX)
  set(shown "${base}/empty/kicad-cli")
  file(WRITE "${shown}" "#!/bin/sh\necho \"$*\" >> '${base}/calls'\necho 9.0.1\n")
  file(CHMOD "${shown}" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  upgrade("shown only" 0 no_design_change ready_for_confirmation)
  file(STRINGS "${base}/calls" calls)
  cp_assert_eq("${calls}" "version --format plain;version --format commit"
    "shown only: calls")
  file(REMOVE "${shown}")
endif()

# A given target. Each change of the design blocks it.
fresh_pair()
cp_schem_edit("${base}/target/bias.kicad_sch"
  "(property \"Value\" \"10k\"" "(property \"Value\" \"12k\"")
edit_answer(target-netlist.xml "<value>10k</value>" "<value>12k</value>")
upgrade("value" 3 design_changed blocked --target "${base}/target")
has_difference("value" differences value_changed)
has_difference("value" differences file_changed)

# KiCad reads the fields and the statements of one unit only, so its netlist is
# equal after a change of another unit. The files have the difference.
foreach(change IN ITEMS
    "field|(property \"Value\" \"|(property \"Value\" \"X|object_field_changed"
    "dnp|(dnp no)|(dnp yes)|object_attribute_changed"
    "bom|(in_bom yes)|(in_bom no)|object_attribute_changed"
    "board|(on_board yes)|(on_board no)|object_attribute_changed"
    "simulation|(exclude_from_sim no)|(exclude_from_sim yes)|object_attribute_changed")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 label)
  list(GET change 1 from)
  list(GET change 2 to)
  list(GET change 3 kind)
  fresh_pair()
  second_unit("${from}" "${to}")
  upgrade("second unit: ${label}" 3 design_changed blocked
    --target "${base}/target")
  has_difference("second unit: ${label}" differences ${kind})
  has_difference("second unit: ${label}" differences file_changed)
endforeach()

# A change that no list of objects has is also not only another format.
fresh_pair()
file(APPEND "${base}/target/bias.kicad_sch" "\n")
upgrade("other bytes" 3 design_changed blocked --target "${base}/target")
has_difference("other bytes" differences file_changed)

# A setting of the rules check can hide a finding.
fresh_pair()
file(READ "${base}/target/dual-follower.kicad_pro" text)
string(JSON text SET "${text}" erc
  "{\"rule_severities\":{\"pin_not_driven\":\"ignore\"}}")
file(WRITE "${base}/target/dual-follower.kicad_pro" "${text}")
upgrade("rule setting" 3 design_changed blocked --target "${base}/target")
has_difference("rule setting" differences rule_setting_changed)

# KiCad changes an object when it saves the target.
fresh_pair()
file(READ "${base}/target/bias.kicad_sch" text)
string(REPLACE "(property \"Value\" \"10k\"" "(property \"Value\" \"11k\""
  text "${text}")
file(WRITE "${base}/stub/bin/answers/bias.kicad_sch" "${text}")
upgrade("changed by the save" 3 design_changed blocked --target "${base}/target")
has_difference("changed by the save" resave_differences object_field_changed)
cp_json_assert_eq("${out}" "fail" "changed by the save" checks 10 result)

# Each project selects the KiCad that it records. A comparison needs one KiCad,
# so the message must name the setting that selects it.
function(two_tools out_text)
  set(share "${base}/other/share/kicad")
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/stub/bin${separator}${base}/other/bin"
    "ProgramFiles=${base}/empty" "TMPDIR=${base}/tmp" "TMP=${base}/tmp"
    "TEMP=${base}/tmp" "KICAD_CLI=" "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS=" "${CLI}" ${ARGN})
  set(${out_text} "${out}" PARENT_SCOPE)
  set(result "${result}" PARENT_SCOPE)
endfunction()
if(UNIX)
  set(separator ":")
  fresh_pair()
  cp_install_stub("${base}/other" "10.0.9"
    "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
  file(APPEND "${base}/other/share/kicad/template/sym-lib-table" "\n")
  cp_run("${base}/cwd" text err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "KICAD_CLI=${base}/other/bin/kicad-cli" "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS=" "${CLI}" inspect "${source}/project")
  string(JSON other GET "${text}" toolchain available 0 libraries symbols
    fingerprint)
  file(READ "${base}/target/copperline-toolchain.json" record)
  string(REGEX REPLACE "fnv1a64:017782bc[0-9a-f]*" "${other}" record "${record}")
  file(WRITE "${base}/target/copperline-toolchain.json" "${record}")
  two_tools(out check upgrade "${base}/project" --target "${base}/target")
  cp_assert_eq("${result}" "7" "two tools: exit ${out}")
  cp_json_assert_eq("${out}" "toolchain_changed" "two tools" error reason)
  string(JSON recovery GET "${out}" error recovery)
  cp_assert_match("${recovery}" "KICAD_CLI" "two tools: recovery")
  cp_json_assert_eq("${out}" "blocked" "two tools" adoption state)
  file(REMOVE_RECURSE "${base}/other")
endif()

fresh_pair()
file(READ "${base}/target/bias.kicad_sch" text)
string(REGEX MATCH "\\(label \"[^\"]*\"\n?[ \t]*\\(at [0-9.]+ [0-9.]+" label "${text}")
if(label STREQUAL "")
  string(REGEX MATCH "\\(hierarchical_label \"[^\"]*\"[^@]*\\(at [0-9.]+ [0-9.]+" label "${text}")
endif()
string(REGEX REPLACE "\\(at [0-9.]+ ([0-9.]+)$" "(at 7.62 \\1" moved "${label}")
cp_schem_edit("${base}/target/bias.kicad_sch" "${label}" "${moved}")
upgrade("moved object" 3 design_changed blocked --target "${base}/target")
has_difference("moved object" differences object_moved)

# The state of the KiCad window is not a part of the design.
fresh_pair()
file(WRITE "${base}/project/dual-follower.kicad_prl" "{}\n")
file(WRITE "${base}/target/dual-follower.kicad_prl" "{ }\n")
upgrade("local state" 0 no_design_change ready_for_confirmation
  --target "${base}/target")

fresh_pair()
file(WRITE "${base}/target/notes.txt" "new\n")
file(WRITE "${base}/project/rules.txt" "old\n")
copperline("files" 3 check upgrade "${base}/project" --target "${base}/target")
has_difference("files" differences file_extra)
has_difference("files" differences file_missing)

fresh_pair()
edit_answer(target-rules.json "power_pin_not_driven" "pin_to_pin")
upgrade("new finding" 3 design_changed blocked --target "${base}/target")
cp_json_assert_eq("${out}" "1" "new finding" findings new)
cp_json_assert_eq("${out}" "1" "new finding" findings fixed)
fresh_pair()
file(READ "${base}/stub/bin/answers/target-rules.json" text)
string(JSON sheet GET "${text}" sheets 0)
string(JSON sheet SET "${sheet}" violations "[]")
string(JSON text SET "${text}" sheets 0 "${sheet}")
file(WRITE "${base}/stub/bin/answers/target-rules.json" "${text}")
upgrade("findings removed" 3 review_required needs_review --target "${base}/target")
cp_json_assert_eq("${out}" "2" "findings removed" findings fixed)

# A partial result never permits an adoption.
fresh_pair()
file(WRITE "${base}/stub/bin/answers/target-rules.json" "{}")
copperline("partial" 5 check upgrade "${base}/project" --target "${base}/target")
cp_json_assert_eq("${out}" "incomplete" "partial" verdict)
cp_json_assert_eq("${out}" "blocked" "partial" adoption state)
cp_json_assert_off("${out}" "partial" complete)
fresh_pair()
file(TOUCH "${base}/stub/bin/stub-upgrade-fail")
refused("save fails" 5 kicad_exit check upgrade "${base}/project"
  --target "${base}/target")

# The private directory is never made in the source or in the target.
fresh_pair()
cp_snapshot("${base}/project" before)
cp_snapshot("${base}/target" target_before)
refused_temporary("temporary files in the source" "${base}/project"
  check upgrade "${base}/project" --target "${base}/target")
refused_temporary("temporary files in the target" "${base}/target"
  check upgrade "${base}/project" --target "${base}/target")
cp_snapshot("${base}/project" after)
cp_snapshot("${base}/target" target_after)
cp_assert_unchanged("${before}" "${after}" "temporary files in the source")
cp_assert_unchanged("${target_before}" "${target_after}"
  "temporary files in the target")

# The private copies must not be in the libraries of KiCad. Its probe finds a
# directory below the share directory. The check of the copy also finds one that
# a link of the libraries reaches.
set(temporary "${base}/stub/share/kicad/new")
file(MAKE_DIRECTORY "${temporary}")
refused("temporary files in the libraries" 5 probe_failed check upgrade
  "${base}/project")
file(REMOVE_RECURSE "${temporary}")
if(UNIX)
  file(RENAME "${base}/stub/share/kicad/footprints" "${base}/linked")
  file(CREATE_LINK "${base}/linked" "${base}/stub/share/kicad/footprints"
    SYMBOLIC)
  set(temporary "${base}/linked/new")
  file(MAKE_DIRECTORY "${temporary}")
  refused("temporary files in linked libraries" 2 invalid_destination
    check upgrade "${base}/project")
  file(GLOB left "${temporary}/*")
  cp_assert_eq("${left}" "" "temporary files in linked libraries")
  file(REMOVE_RECURSE "${temporary}")
  file(REMOVE "${base}/stub/share/kicad/footprints")
  file(RENAME "${base}/linked" "${base}/stub/share/kicad/footprints")
endif()
set(temporary "${base}/tmp")

# A source of an older KiCad has no result of its own KiCad.
fresh()
file(TOUCH "${base}/stub/bin/stub-upgrade")
foreach(file IN ITEMS dual-follower bias)
  cp_schem_edit("${base}/project/${file}.kicad_sch" "(version 20260306)"
    "(version 20231120)")
endforeach()
upgrade("older source" 3 inspection_only blocked)
cp_json_assert_on("${out}" "older source" adoption format_conversion)
cp_json_assert_eq("${out}" "no_evidence" "older source" adoption evidence_problem)
cp_json_assert_eq("${out}" "0" "older source" differences blocking)
has_difference("older source" differences file_format_only)
next_step("older source"
  "^Run 'copperline roundtrip <project> --copy <new-directory> --convert'")

# The conversion of a local library is also only another format, and another part
# in it is a change of the design.
fresh_recorded()
file(TOUCH "${base}/stub/bin/stub-upgrade")
file(COPY "${FIXTURES}/kicad9-mini/Kicad9_Local.kicad_sym"
  "${FIXTURES}/kicad9-mini/sym-lib-table" DESTINATION "${base}/project")
upgrade("older library" 3 inspection_only blocked)
cp_json_assert_eq("${out}" "0" "older library" differences blocking)
has_difference("older library" differences file_format_only)
file(COPY "${base}/project/" DESTINATION "${base}/target")
answer(netlist.xml target-netlist.xml)
answer(rules.json target-rules.json)
answer(drawings.txt target-drawings)
cp_schem_edit("${base}/target/Kicad9_Local.kicad_sym" "DUAL_MINI" "DUAL_OTHER")
cp_schem_edit("${base}/target/Kicad9_Local.kicad_sym" "(version 20241209)"
  "(version 20251024)")
upgrade("other library" 3 inspection_only blocked --target "${base}/target")
cp_json_assert_eq("${out}" "1" "other library" differences blocking)
has_difference("other library" differences file_changed)
refused("older baseline" 4 format_conversion_required generate expectation
  --project "${base}/project" --output "${base}/old.json")

# Stored evidence is only for these files, this KiCad and these libraries.
fresh()
record_toolchain()
file(REMOVE "${base}/evidence.json")
copperline("evidence" 0 generate expectation --project "${base}/project"
  --output "${base}/evidence.json")
upgrade("recorded" 0 no_design_change ready_for_confirmation)
cp_json_assert_eq("${out}" "recorded_toolchain" "recorded" adoption source_basis)
upgrade("with evidence" 0 no_design_change ready_for_confirmation
  --evidence "${base}/evidence.json")
cp_json_assert_eq("${out}" "stored_evidence" "with evidence" adoption source_basis)
file(APPEND "${base}/project/bias.kicad_sch" "\n")
upgrade("other input" 3 inspection_only blocked --evidence "${base}/evidence.json")
cp_json_assert_eq("${out}" "other_inputs" "other input" adoption evidence_problem)

fresh()
file(REMOVE "${base}/plain.json")
copperline("plain evidence" 0 generate expectation --project "${base}/project"
  --output "${base}/plain.json")
upgrade("no record" 3 inspection_only blocked --evidence "${base}/plain.json")
cp_json_assert_eq("${out}" "no_recorded_toolchain" "no record" adoption
  evidence_problem)
foreach(item IN ITEMS "dbb37d93=dbb37d92=other_toolchain"
    "017782bc=017782bd=other_libraries")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 from)
  list(GET item 1 to)
  list(GET item 2 problem)
  fresh()
  record_toolchain()
  cp_schem_edit("${base}/project/copperline-toolchain.json" "${from}" "${to}")
  file(REMOVE "${base}/plain.json")
  copperline("${problem}: evidence" 0 generate expectation
    --project "${base}/project" --output "${base}/plain.json")
  upgrade("${problem}" 3 inspection_only blocked --evidence "${base}/plain.json")
  cp_json_assert_eq("${out}" "${problem}" "${problem}" adoption evidence_problem)
endforeach()
message(STATUS "PASS installed_upgrade_check")
