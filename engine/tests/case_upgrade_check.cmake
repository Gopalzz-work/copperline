# Ticket #16 without KiCad: a project before and after an upgrade. The target has
# its own answers of the stub.
cmake_policy(SET CMP0054 NEW)
set(base "${WORK}/upgrade-check")
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)

function(fresh_pair)
  fresh()
  file(COPY "${base}/project/" DESTINATION "${base}/target")
  answer(netlist.xml target-netlist.xml)
  answer(rules.json target-rules.json)
  answer(drawings.txt target-drawings)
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
fresh()
upgrade("same" 0 no_design_change ready_for_confirmation)
cp_json_assert_eq("${out}" "current_formats" "same" adoption source_basis)
string(JSON summary GET "${out}" summary)
cp_assert_match("${summary}" "^No design change. 3 sheets, 5 parts and 16 pins compared. 0 blocking differences." "same")
foreach(i RANGE 10)
  cp_json_assert_eq("${out}" "pass" "same: check ${i}" checks ${i} result)
endforeach()
cp_json_assert_eq("${out}" "not_applicable" "same: board" checks 11 result)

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

# The conversion of a local library is also only another format, and another part
# in it is a change of the design.
fresh()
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
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/project/copperline-toolchain.json")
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
foreach(item IN ITEMS "e432beac=e432beab=other_toolchain"
    "017782bc=017782bd=other_libraries")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 from)
  list(GET item 1 to)
  list(GET item 2 problem)
  fresh()
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${base}/project/copperline-toolchain.json")
  cp_schem_edit("${base}/project/copperline-toolchain.json" "${from}" "${to}")
  file(REMOVE "${base}/plain.json")
  copperline("${problem}: evidence" 0 generate expectation
    --project "${base}/project" --output "${base}/plain.json")
  upgrade("${problem}" 3 inspection_only blocked --evidence "${base}/plain.json")
  cp_json_assert_eq("${out}" "${problem}" "${problem}" adoption evidence_problem)
endforeach()
message(STATUS "PASS installed_upgrade_check")
