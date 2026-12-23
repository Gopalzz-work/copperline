# Ticket #16 with the pinned KiCad 10: real reports of accepted, changed and
# upgraded projects.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-check-real")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/check_units.cmake" NO_POLICY_SCOPE)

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

# KiCad uses the state of the symbol, of each sheet above it and of each rule
# area around it, and its netlist has one unit of a part only.
function(units_result label status key value)
  copperline("units ${label}" "${status}" check schematic "${base}/units"
    --expect "${base}/units.json")
  cp_json_assert_eq("${out}" "${value}" "units ${label}" ${key})
  set(out "${out}" PARENT_SCOPE)
endfunction()
function(copy_units)
  file(REMOVE_RECURSE "${base}/units")
  file(COPY "${UNITS}/project/" DESTINATION "${base}/units")
endfunction()
copy_units()
copperline("units" 0 generate expectation --project "${base}/units" --output
  "${base}/units.json")
units_result(same 0 verdict pass)
kicad_nets("${base}/units" units nets components)
# KiCad does not say that unit 2 of U2 is not fitted.
set_statement("${base}/units/outer.kicad_sch" "(dnp no)" "(dnp yes)" "(sheet\n"
  "\"LEFT\"" "(sheet\n")
kicad_nets("${base}/units" units nets_after components_after)
cp_assert_eq("${components_after}" "${components}" "units: netlist of KiCad")
units_result(sheet 3 verdict fail)
cp_json_assert_eq("${out}" "unit_attributes_differ" "units sheet" differences
  items 0 kind)
# KiCad finds that unit 1 of U1 is in the area. Copperline gives no result.
copy_units()
add_area("${base}/units/units.kicad_sch" "(dnp no)" "(dnp yes)")
kicad_nets("${base}/units" units nets_after components_after)
cp_assert_match("${components_after}" "<property name=\"dnp\"/>"
  "units: area in KiCad")
units_result(area 3 verdict incomplete)
cp_json_assert_eq("${out}" "rule_area_units" "units area" error reason)
# Each unit is not fitted: by its symbol, or by the sheet OUTER.
copy_units()
file(READ "${base}/units/units.kicad_sch" text)
string(REPLACE "(dnp no)" "(dnp yes)" text "${text}")
file(WRITE "${base}/units/units.kicad_sch" "${text}")
file(REMOVE "${base}/units.json")
copperline("units not fitted" 0 generate expectation --project "${base}/units"
  --output "${base}/units.json")
units_result("not fitted" 0 verdict pass)
file(READ "${base}/units.json" text)
cp_assert_match("${text}" "\"fitted\":false" "units not fitted: expectation")

# KiCad writes a field of the user with the name of a statement as another
# property. The part is still fitted.
copy_project(user_field)
file(READ "${base}/user_field/bias.kicad_sch" text)
string(REPLACE "(property \"Manufacturer\"" "(property \"dnp\" \"yes\"
\t\t\t(at 0 0 0)
\t\t\t(effects (font (size 1.27 1.27)) (hide yes)))
\t\t(property \"Manufacturer\"" text "${text}")
file(WRITE "${base}/user_field/bias.kicad_sch" "${text}")
check(user_field 3 fail)
cp_json_assert_eq("${out}" "fail" "user field: fields" checks 2 result)
cp_json_assert_eq("${out}" "pass" "user field: fitted" checks 3 result)

# KiCad applies these settings, and its report does not name the pin map.
copy_project(settings)
file(READ "${base}/settings/dual-follower.kicad_pro" text)
set(row "[0,0,0,0,0,0,0,0,0,0,0,0]")
string(JSON text SET "${text}" erc "{\"rule_severities\":{\"power_pin_not_driven\":\"ignore\"},\"pin_map\":[${row},${row},${row},${row},${row},${row},${row},${row},${row},${row},${row},${row}]}")
file(WRITE "${base}/settings/dual-follower.kicad_pro" "${text}")
check(settings 3 fail)
cp_json_assert_eq("${out}" "0" "settings" findings new)
cp_json_assert_eq("${out}" "1" "settings" findings fixed)
string(FIND "${out}" "\"kind\":\"rule_setting_changed\"" at)
if(at EQUAL -1)
  cp_fail("settings: the report does not have the pin map: ${out}")
endif()

# A sheet that is not there never gives a result.
copy_project(missing)
file(REMOVE "${base}/missing/bias.kicad_sch")
cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
  "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
  "COPPERLINE_KICAD_TIMEOUT_MS=60000" "${CLI}"
  check schematic "${base}/missing" --expect "${base}/expect.json")
cp_assert_eq("${result}" "2" "missing sheet: exit ${out}")
cp_json_assert_eq("${out}" "incomplete" "missing sheet" verdict)

# Upgrades: ten sheets with the current format, and a project of KiCad 9.
# Without a record of its KiCad, a project has no accepted source. The one next
# step of the report makes the copy that has it.
file(COPY "${FIXTURES}/connectivity-mini" DESTINATION "${base}/plain")
copperline("no record" 3 check upgrade "${base}/plain/connectivity-mini")
cp_json_assert_eq("${out}" "inspection_only" "no record" verdict)
string(JSON step GET "${out}" adoption next_step)
cp_assert_match("${step}" "copperline roundtrip <project> --copy <new-directory> --toolchain-only"
  "no record: next step")
copperline("next step" 0 roundtrip "${base}/plain/connectivity-mini" --copy
  "${base}/connectivity-mini" --toolchain-only)
copperline("record" 0 roundtrip "${base}/accepted" --copy "${base}/recorded"
  --toolchain-only)
file(COPY "${FIXTURES}/kicad9-mini" DESTINATION "${base}")
foreach(item IN ITEMS "connectivity-mini=0=no_design_change"
    "kicad9-mini=3=inspection_only")
  string(REPLACE "=" ";" item "${item}")
  list(GET item 0 name)
  list(GET item 1 status)
  list(GET item 2 verdict)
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
file(COPY_FILE "${base}/recorded/copperline-toolchain.json"
  "${base}/labels/copperline-toolchain.json")
copperline("changed target" 3 check upgrade "${base}/recorded" --target
  "${base}/labels")
cp_json_assert_eq("${out}" "design_changed" "changed target" verdict)
cp_json_assert_eq("${out}" "blocked" "changed target" adoption state)

# The netlist of KiCad does not show the statements of the second unit, and the
# files do. The save of the target alone is only another format.
file(READ "${base}/recorded/dual-follower.kicad_sch" text)
string(FIND "${text}" "(unit 2)" at)
string(SUBSTRING "${text}" 0 ${at} head)
string(SUBSTRING "${text}" ${at} -1 tail)
string(FIND "${tail}" "(dnp no)" found)
string(SUBSTRING "${tail}" 0 ${found} middle)
math(EXPR found "${found} + 8")
string(SUBSTRING "${tail}" ${found} -1 tail)
file(COPY "${base}/recorded/" DESTINATION "${base}/unit")
file(WRITE "${base}/unit/dual-follower.kicad_sch"
  "${head}${middle}(dnp yes)${tail}")
copperline("second unit" 3 check upgrade "${base}/recorded" --target "${base}/unit")
cp_json_assert_eq("${out}" "design_changed" "second unit" verdict)
cp_json_assert_eq("${out}" "1" "second unit: attribute" checks 3 differences)
cp_json_assert_eq("${out}" "pass" "second unit: connectivity" checks 4 result)
file(COPY "${base}/recorded/" DESTINATION "${base}/saved")
kicad("saved" sch upgrade --force "${base}/saved/bias.kicad_sch")
copperline("saved" 0 check upgrade "${base}/recorded" --target "${base}/saved")
cp_json_assert_eq("${out}" "no_design_change" "saved" verdict)
string(FIND "${out}" "\"kind\":\"file_format_only\"" at)
if(at EQUAL -1)
  cp_fail("saved: no format difference: ${out}")
endif()
check_installation()
message(STATUS "PASS installed_schematic_real_check")
