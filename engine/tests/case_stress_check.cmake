# The installed command checks each stress fixture. The expected numbers are those
# of fixtures/stress/README.md, which a person can calculate again.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

if(NOT DEFINED CLI OR NOT DEFINED FIXTURES OR NOT DEFINED WORK)
  message(FATAL_ERROR "CLI, FIXTURES and WORK are required")
endif()
set(base "${WORK}/stress-check")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd")
file(COPY "${FIXTURES}/stress" DESTINATION "${base}")
set(stress "${base}/stress")
cp_snapshot("${stress}" before)
set(check_count 0)

# Run the command without a KiCad installation and require the exit status.
function(stress_run label expected)
  cp_run("${base}/cwd" out err status "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "${CLI}" check stress
    ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${status}" "${expected}" "${label}: exit status")
  set(report "${out}" PARENT_SCOPE)
  math(EXPR check_count "${check_count}+1")
  set(check_count "${check_count}" PARENT_SCOPE)
endfunction()

# Require one result: ID STATE REASON VALUE LIMIT MARGIN. A minus sign is an
# absent value. limit_name is limit_max or limit_min.
function(expect_stress id state reason limit_name value limit margin)
  string(JSON count LENGTH "${report}" results)
  set(index 0)
  while(index LESS count)
    string(JSON found GET "${report}" results ${index} id)
    if(found STREQUAL id)
      cp_json_assert_eq("${report}" "${state}" "${id}" results ${index} state)
      if(NOT reason STREQUAL "-")
        cp_json_assert_eq("${report}" "${reason}" "${id}" results ${index}
          reason)
      endif()
      if(NOT value STREQUAL "-")
        cp_json_assert_eq("${report}" "${value}" "${id}" results ${index} value)
        cp_json_assert_eq("${report}" "${limit}" "${id}" results ${index}
          ${limit_name})
        cp_json_assert_eq("${report}" "${margin}" "${id}" results ${index}
          margin)
      endif()
      return()
    endif()
    math(EXPR index "${index}+1")
  endwhile()
  cp_fail("the report has no result ${id}")
endfunction()

# Require the fault to be in one list of the coverage.
function(expect_coverage group fault)
  string(JSON found GET "${report}" coverage ${group})
  string(FIND "${found}" "\"${fault}\"" position)
  if(position EQUAL -1)
    cp_fail("coverage.${group} does not have ${fault}")
  endif()
endfunction()

function(expect_counts label pass fail not_checked not_applicable)
  foreach(name IN ITEMS pass fail not_checked not_applicable)
    cp_json_assert_eq("${report}" "${${name}}" "${label}: ${name}" counts
      ${name})
  endforeach()
  cp_json_assert_off("${report}" "${label}: verified" design_verified)
  cp_json_assert_off("${report}" "${label}: changed" changed)
endfunction()

stress_run("nominal" 0 "${stress}/nominal.stress.json")
set(nominal "${report}")
expect_counts("nominal" 222 0 0 125)
cp_json_assert_on("${report}" "nominal" ok)
cp_json_assert_on("${report}" "nominal" complete)
cp_json_assert_on("${report}" "nominal rails" rails ok)
cp_json_assert_eq("${report}" "copperline.stress-check.v1" "nominal" schema)
cp_json_assert_eq("${report}" "check_stress" "nominal" operation)
cp_json_assert_eq("${report}" "not_assessed" "EMC" compliance emc)
cp_json_assert_eq("${report}" "not_assessed" "safety" compliance safety)
string(JSON count LENGTH "${report}" not_checked)
if(count LESS 10)
  cp_fail("the report names only ${count} limits of the check")
endif()
string(JSON count LENGTH "${report}" coverage required_physical_tests)
cp_assert_eq("${count}" "16" "physical tests that are necessary")
expect_coverage(demonstrated_by_calculation input-surge)
expect_coverage(supply_lost_only pull-up-open)
expect_stress("temperature:regulator/c_u1/worst_case" pass - limit_max
  "77.304 degC" "115 degC" "37.696 degC")
expect_stress("power:r4/c_r4/worst_case" pass - limit_max
  "0.093690986629 W" "0.1 W" "0.006309013371 W")
expect_stress("tolerance:logic-rail/worst_case" pass - limit_max
  "3.380254364358 V" "3.45 V" "0.069745635642 V")
expect_stress("protection:input-surge/input-surge/worst_case" pass - limit_max
  "24 A" "30 A" "6 A")
expect_stress("fault:input-surge/c_u4.1/worst_case" pass - limit_max
  "9.2 V" "10 V" "0.8 V")
expect_stress("fault:input-reversed/c_u4.1/worst_case" pass - limit_min
  "-0.1 V" "-0.3 V" "0.2 V")
expect_stress("short_circuit:logic-rail-short/c_c2/worst_case" pass - limit_max
  "0.45 A" "0.6 A" "0.15 A")
stress_run("repeated" 0 "${stress}/nominal.stress.json")
cp_assert_eq("${report}" "${nominal}" "the same input gives the same report")

# Below the nominal power rating, but above the limit at this temperature.
stress_run("derating" 3 "${stress}/derating.stress.json")
cp_json_assert_off("${report}" "derating" ok)
cp_json_assert_on("${report}" "derating" complete)
expect_counts("derating" 221 1 0 125)
expect_stress("power:r4/c_r4/worst_case" fail above_derated_limit limit_max
  "0.093926865246 W" "0.070588235293 W" "-0.023338629953 W")
cp_assert_match("${report}" "Resistor page 2, figure 1" "derating: the curve")
cp_assert_match("${report}" "Derating policy, line 6" "derating: the policy")

# A part without sufficient thermal data does not pass.
stress_run("no thermal data" 3 "${stress}/no-thermal-data.stress.json")
cp_json_assert_off("${report}" "no thermal data" complete)
expect_counts("no thermal data" 216 0 8 123)
expect_stress("power:r4/c_r4/worst_case" not_checked insufficient_thermal_data
  limit_max - - -)
expect_stress("temperature:regulator/c_u1/worst_case" not_checked
  insufficient_thermal_data limit_max - - -)
expect_coverage(missing_model "power:r4/c_r4/worst_case")

# The regulator survives the surge, but another load on its input does not.
stress_run("exposed load" 3 "${stress}/exposed-load.stress.json")
expect_counts("exposed load" 218 4 0 125)
expect_stress("fault:input-surge/c_u1.1/worst_case" pass - limit_max
  "9.2 V" "12 V" "2.8 V")
expect_stress("fault:input-surge/c_u4.1/worst_case" fail exposed limit_max
  "9.2 V" "6 V" "-3.2 V")
expect_coverage(failed input-surge)

# The result changes with a source file, and an old review does not pass.
file(READ "${stress}/nominal.stress.json" text)
string(REPLACE "\"max\": 60," "\"max\": 61," changed "${text}")
file(WRITE "${stress}/stale.stress.json" "${changed}")
stress_run("stale review" 3 "${stress}/stale.stress.json")
cp_json_assert_off("${report}" "stale review" complete)
expect_stress("temperature:regulator/c_u1/worst_case" not_checked stale_review
  limit_max - - -)
file(REMOVE "${stress}/stale.stress.json")

# Invalid input gives a report and the exit status 2.
file(WRITE "${base}/broken.json" "{not json")
string(REPLACE "\"board.rails.json\"" "\"../stress/board.rails.json\"" escape
  "${text}")
file(WRITE "${stress}/escape.stress.json" "${escape}")
foreach(path IN ITEMS "${base}/broken.json" "${base}/absent.json"
    "${stress}/escape.stress.json")
  stress_run("invalid ${path}" 2 "${path}")
  cp_json_assert_off("${report}" "invalid" ok)
  cp_json_assert_off("${report}" "invalid" complete)
  cp_json_assert_type("${report}" "OBJECT" "invalid" error)
endforeach()
file(REMOVE "${stress}/escape.stress.json")
stress_run("no path" 2)
cp_json_assert_eq("${report}" "usage" "no path" error reason)
stress_run("unknown option" 2 --fast "${stress}/nominal.stress.json")
stress_run("two paths" 2 "${stress}/nominal.stress.json"
  "${stress}/derating.stress.json")
stress_run("help" 0 --help)
cp_assert_match("${report}" "does not show compliance" "help")

# The operator document explains each code and each assumption.
file(READ "${SOURCE_DIR}/engine/src/stress_text.c" codes)
file(READ "${SOURCE_DIR}/docs/stress-check.md" document)
string(REGEX MATCHALL "{\"[a-z_]+\"," codes "${codes}")
list(LENGTH codes code_count)
if(code_count LESS 60)
  cp_fail("only ${code_count} codes were found")
endif()
foreach(code IN LISTS codes)
  string(REGEX REPLACE "[^a-z_]" "" code "${code}")
  string(FIND "${document}" "| `${code}` |" position)
  if(position EQUAL -1)
    cp_fail("docs/stress-check.md does not explain ${code}")
  endif()
endforeach()

cp_snapshot("${stress}" after)
cp_assert_eq("${after}" "${before}" "the check changed its input")
if(check_count LESS 12)
  cp_fail("only ${check_count} commands ran")
endif()
message(STATUS "PASS installed_stress_check (${check_count} commands)")
