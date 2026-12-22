# Ticket #16 with the pinned KiCad 10: real reports of accepted, changed and
# upgraded projects.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-check-real")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

function(check label status verdict)
  copperline("${label}" "${status}" check schematic "${base}/${label}"
    --expect "${base}/expect.json")
  cp_json_assert_eq("${out}" "${verdict}" "${label}" verdict)
  cp_json_assert_on("${out}" "${label}: complete" complete)
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(first_difference label kind)
  cp_json_assert_eq("${out}" "${kind}" "${label}" differences items 0 kind)
endfunction()

# A copy of the accepted project with another name of its directory.
function(copy_project label)
  file(COPY "${FIXTURES}/schematic-check/project/" DESTINATION "${base}/${label}")
endfunction()

copy_project(accepted)
copperline("accepted" 0 generate expectation --project "${base}/accepted"
  --output "${base}/expect.json")
cp_json_assert_eq("${out}" "2" "accepted" findings)

# Two labels change places. The rules report stays the same.
copy_project(labels)
set(file "${base}/labels/dual-follower.kicad_sch")
file(READ "${file}" text)
string(REPLACE "(label \"BIAS_A\"" "(label \"@\"" text "${text}")
string(REPLACE "(label \"BIAS_B\"" "(label \"BIAS_A\"" text "${text}")
string(REPLACE "(label \"@\"" "(label \"BIAS_B\"" text "${text}")
string(REGEX MATCHALL "label \"BIAS_A\"" labels "${text}")
if(labels STREQUAL "")
  cp_fail("the fixture has no label BIAS_A")
endif()
file(WRITE "${file}" "${text}")
check(labels 3 fail)
cp_json_assert_eq("${out}" "fail" "labels: connectivity" checks 4 result)
cp_json_assert_eq("${out}" "pass" "labels: rules" checks 5 result)
cp_json_assert_eq("${out}" "0" "labels" findings new)

# A new annotation is not a change of the wiring.
copy_project(annotation)
foreach(name IN ITEMS dual-follower bias)
  set(file "${base}/annotation/${name}.kicad_sch")
  file(READ "${file}" text)
  string(REPLACE "\"R201\"" "\"R901\"" text "${text}")
  file(WRITE "${file}" "${text}")
endforeach()
check(annotation 0 pass)
first_difference(annotation reference_changed)

# Parts that are not fitted.
copy_project(fields)
file(READ "${base}/fields/bias.kicad_sch" text)
string(REPLACE "(dnp no)" "(dnp yes)" text "${text}")
file(WRITE "${base}/fields/bias.kicad_sch" "${text}")
check(fields 3 fail)
cp_json_assert_eq("${out}" "fail" "fields: fitted" checks 3 result)
cp_json_assert_eq("${out}" "pass" "fields: connectivity" checks 4 result)

# A sheet that is not there never gives a result.
copy_project(missing)
file(REMOVE "${base}/missing/bias.kicad_sch")
cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
  "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}" "${CLI}"
  check schematic "${base}/missing" --expect "${base}/expect.json")
cp_assert_eq("${result}" "2" "missing sheet: exit ${out}")
cp_json_assert_eq("${out}" "incomplete" "missing sheet" verdict)

# Upgrades: ten sheets with the current format, and a project of KiCad 9.
foreach(item IN ITEMS "connectivity-mini=0=no_design_change"
    "kicad9-mini=3=inspection_only")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 status)
  list(GET item 2 verdict)
  file(COPY "${FIXTURES}/${name}" DESTINATION "${base}")
  cp_snapshot("${base}/${name}" before)
  copperline("${name}" "${status}" check upgrade "${base}/${name}")
  cp_snapshot("${base}/${name}" after)
  cp_assert_unchanged("${before}" "${after}" "${name}")
  cp_json_assert_eq("${out}" "${verdict}" "${name}" verdict)
  cp_json_assert_on("${out}" "${name}: complete" complete)
  cp_json_assert_eq("${out}" "0" "${name}" differences blocking)
  cp_json_assert_eq("${out}" "0" "${name}" differences review)
endforeach()
cp_json_assert_on("${out}" "kicad9-mini" adoption format_conversion)

# The change of two labels between the source and its upgrade.
copperline("changed target" 3 check upgrade "${base}/accepted" --target
  "${base}/labels")
cp_json_assert_eq("${out}" "design_changed" "changed target" verdict)
cp_json_assert_eq("${out}" "blocked" "changed target" adoption state)
check_installation()
message(STATUS "PASS installed_schematic_real_check")
