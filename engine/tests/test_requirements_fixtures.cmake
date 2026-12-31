cmake_minimum_required(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)

set(fixture_dir "${CMAKE_CURRENT_LIST_DIR}/../../fixtures/requirements")
file(READ "${fixture_dir}/requirements-ambiguous.json" ambiguous)
file(READ "${fixture_dir}/requirements-resolved.json" resolved)
file(READ "${fixture_dir}/requirements-partial.json" partial)

function(cp_expect_json expected json label)
  string(JSON actual ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(error)
    message(FATAL_ERROR "${label}: ${error}")
  endif()
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "${label}: expected '${expected}', got '${actual}'")
  endif()
endfunction()

function(cp_expect_length expected json label)
  string(JSON count ERROR_VARIABLE error LENGTH "${json}" ${ARGN})
  if(error)
    message(FATAL_ERROR "${label}: ${error}")
  endif()
  if(NOT count STREQUAL expected)
    message(FATAL_ERROR "${label}: expected '${expected}', got '${count}'")
  endif()
endfunction()

function(cp_fixture_get out_var json label)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(error)
    message(FATAL_ERROR "${label}: ${error}")
  endif()
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

cp_expect_json("copperline.requirements/1" "${ambiguous}"
  "ambiguous schema" schema)
cp_expect_length(1 "${ambiguous}" "ambiguous requirements length" requirements)
cp_expect_json("PWR-01" "${ambiguous}" "ambiguous requirement ID"
  requirements 0 id)
cp_expect_length(2 "${ambiguous}" "ambiguous source count"
  requirements 0 sources)
cp_expect_json("brief#output" "${ambiguous}" "ambiguous output source"
  requirements 0 sources 0 reference)
cp_expect_json("The 24 V input supply shall produce 5 V for the panel controller."
  "${ambiguous}" "ambiguous output excerpt"
  requirements 0 sources 0 excerpt)
cp_expect_json("brief#load" "${ambiguous}" "ambiguous load source"
  requirements 0 sources 1 reference)
cp_expect_json("The supply shall deliver 2 A." "${ambiguous}"
  "ambiguous load excerpt" requirements 0 sources 1 excerpt)
cp_expect_json("+5V" "${ambiguous}" "ambiguous subject" requirements 0 subject)
cp_expect_json("steady_state_voltage" "${ambiguous}" "ambiguous measurement"
  requirements 0 measurement)
cp_expect_json("4.75" "${ambiguous}" "ambiguous minimum value"
  requirements 0 limits min value)
cp_expect_json("V" "${ambiguous}" "ambiguous minimum unit"
  requirements 0 limits min unit)
cp_expect_json("5.25" "${ambiguous}" "ambiguous maximum value"
  requirements 0 limits max value)
cp_expect_json("V" "${ambiguous}" "ambiguous maximum unit"
  requirements 0 limits max unit)
cp_expect_length(1 "${ambiguous}" "ambiguous operating point count"
  requirements 0 operating_points)
cp_expect_json("nominal" "${ambiguous}" "ambiguous operating point"
  requirements 0 operating_points 0 point)
cp_expect_length(3 "${ambiguous}" "ambiguous condition count"
  requirements 0 operating_points 0 conditions)
cp_expect_json("load" "${ambiguous}" "ambiguous load condition name"
  requirements 0 operating_points 0 conditions 1 name)
cp_expect_json("2" "${ambiguous}" "ambiguous load minimum"
  requirements 0 operating_points 0 conditions 1 min)
cp_expect_json("2" "${ambiguous}" "ambiguous load maximum"
  requirements 0 operating_points 0 conditions 1 max)
cp_expect_json("A" "${ambiguous}" "ambiguous load unit"
  requirements 0 operating_points 0 conditions 1 unit)

cp_expect_json("copperline.requirements/1" "${resolved}"
  "resolved schema" schema)
cp_expect_length(1 "${resolved}" "resolved requirements length" requirements)
cp_expect_json("PWR-01" "${resolved}" "resolved requirement ID"
  requirements 0 id)
cp_expect_length(2 "${resolved}" "resolved source count"
  requirements 0 sources)
cp_expect_json("brief#output" "${resolved}" "resolved output source"
  requirements 0 sources 0 reference)
cp_expect_json("brief#load" "${resolved}" "resolved load source"
  requirements 0 sources 1 reference)
cp_expect_json("The supply shall deliver 2 A." "${resolved}"
  "resolved load excerpt" requirements 0 sources 1 excerpt)
cp_expect_length(3 "${resolved}" "resolved operating point count"
  requirements 0 operating_points)
cp_expect_json("nominal" "${resolved}" "resolved nominal point"
  requirements 0 operating_points 0 point)
cp_expect_json("worst_case" "${resolved}" "resolved worst-case point"
  requirements 0 operating_points 1 point)
cp_expect_json("transient" "${resolved}" "resolved transient point"
  requirements 0 operating_points 2 point)
cp_expect_length(4 "${resolved}" "resolved nominal condition count"
  requirements 0 operating_points 0 conditions)
cp_expect_json("load_mode" "${resolved}" "resolved nominal mode name"
  requirements 0 operating_points 0 conditions 3 name)
cp_expect_json("load_mode" "${resolved}" "resolved nominal mode kind"
  requirements 0 operating_points 0 conditions 3 kind)
cp_expect_json("continuous" "${resolved}" "resolved nominal mode"
  requirements 0 operating_points 0 conditions 3 mode)
cp_expect_json("continuous" "${resolved}" "resolved worst-case mode"
  requirements 0 operating_points 1 conditions 3 mode)
cp_expect_json("peak" "${resolved}" "resolved transient mode"
  requirements 0 operating_points 2 conditions 3 mode)
cp_expect_length(1 "${resolved}" "resolved trace count" resolutions)
cp_expect_json("PWR-01" "${resolved}" "resolved trace requirement ID"
  resolutions 0 requirement_id)
cp_expect_json("brief#load" "${resolved}" "resolved trace source"
  resolutions 0 source_reference)
cp_expect_json("The supply shall deliver 2 A." "${resolved}"
  "resolved trace excerpt" resolutions 0 source_excerpt)
cp_expect_json("+5V" "${resolved}" "resolved trace subject"
  resolutions 0 subject)
cp_expect_json("nominal" "${resolved}" "resolved trace point"
  resolutions 0 point)
cp_expect_json("load" "${resolved}" "resolved trace condition name"
  resolutions 0 condition_name)
cp_expect_json("2" "${resolved}" "resolved trace minimum"
  resolutions 0 min value)
cp_expect_json("A" "${resolved}" "resolved trace minimum unit"
  resolutions 0 min unit)
cp_expect_json("2" "${resolved}" "resolved trace maximum"
  resolutions 0 max value)
cp_expect_json("A" "${resolved}" "resolved trace maximum unit"
  resolutions 0 max unit)
cp_expect_json("continuous" "${resolved}" "resolved trace mode"
  resolutions 0 resolved_mode)
cp_expect_json("engineer:review-1" "${resolved}" "resolved trace source token"
  resolutions 0 resolution_source)

cp_expect_json("copperline.requirements/1" "${partial}"
  "partial schema" schema)
cp_expect_length(1 "${partial}" "partial requirements length" requirements)
cp_expect_json("PWR-01" "${partial}" "partial requirement ID"
  requirements 0 id)
cp_expect_length(2 "${partial}" "partial operating point count"
  requirements 0 operating_points)
cp_expect_json("nominal" "${partial}" "partial nominal point"
  requirements 0 operating_points 0 point)
cp_expect_length(4 "${partial}" "partial nominal condition count"
  requirements 0 operating_points 0 conditions)
cp_expect_json("load_mode" "${partial}" "partial nominal mode name"
  requirements 0 operating_points 0 conditions 3 name)
cp_expect_json("load_mode" "${partial}" "partial nominal mode kind"
  requirements 0 operating_points 0 conditions 3 kind)
cp_expect_json("continuous" "${partial}" "partial nominal mode"
  requirements 0 operating_points 0 conditions 3 mode)
cp_expect_json("transient" "${partial}" "partial transient point"
  requirements 0 operating_points 1 point)
cp_expect_length(3 "${partial}" "partial transient condition count"
  requirements 0 operating_points 1 conditions)
cp_expect_json("load" "${partial}" "partial transient load name"
  requirements 0 operating_points 1 conditions 1 name)
cp_expect_json("2" "${partial}" "partial transient load min"
  requirements 0 operating_points 1 conditions 1 min)
cp_expect_json("A" "${partial}" "partial transient load unit"
  requirements 0 operating_points 1 conditions 1 unit)

cp_fixture_get(ambiguous_id "${ambiguous}" "ambiguous ID"
  requirements 0 id)
cp_fixture_get(ambiguous_subject "${ambiguous}" "ambiguous subject"
  requirements 0 subject)
cp_fixture_get(ambiguous_point "${ambiguous}" "ambiguous point"
  requirements 0 operating_points 0 point)
cp_fixture_get(ambiguous_condition "${ambiguous}"
  "ambiguous condition name" requirements 0 operating_points 0 conditions 1 name)
cp_fixture_get(ambiguous_reference "${ambiguous}"
  "ambiguous source reference" requirements 0 sources 1 reference)
cp_fixture_get(ambiguous_excerpt "${ambiguous}"
  "ambiguous source excerpt" requirements 0 sources 1 excerpt)
cp_fixture_get(ambiguous_min "${ambiguous}"
  "ambiguous load minimum" requirements 0 operating_points 0 conditions 1 min)
cp_fixture_get(ambiguous_max "${ambiguous}"
  "ambiguous load maximum" requirements 0 operating_points 0 conditions 1 max)
cp_fixture_get(ambiguous_unit "${ambiguous}"
  "ambiguous load unit" requirements 0 operating_points 0 conditions 1 unit)
cp_fixture_get(resolved_id "${resolved}" "resolved trace ID"
  resolutions 0 requirement_id)
cp_fixture_get(resolved_subject "${resolved}" "resolved trace subject"
  resolutions 0 subject)
cp_fixture_get(resolved_point "${resolved}" "resolved trace point"
  resolutions 0 point)
cp_fixture_get(resolved_condition "${resolved}"
  "resolved trace condition" resolutions 0 condition_name)
cp_fixture_get(resolved_reference "${resolved}"
  "resolved trace reference" resolutions 0 source_reference)
cp_fixture_get(resolved_excerpt "${resolved}"
  "resolved trace excerpt" resolutions 0 source_excerpt)
cp_fixture_get(resolved_min "${resolved}"
  "resolved trace minimum" resolutions 0 min value)
cp_fixture_get(resolved_max "${resolved}"
  "resolved trace maximum" resolutions 0 max value)
cp_fixture_get(resolved_unit "${resolved}"
  "resolved trace unit" resolutions 0 min unit)

foreach(pair
    "ID|${ambiguous_id}|${resolved_id}"
    "subject|${ambiguous_subject}|${resolved_subject}"
    "point|${ambiguous_point}|${resolved_point}"
    "condition|${ambiguous_condition}|${resolved_condition}"
    "reference|${ambiguous_reference}|${resolved_reference}"
    "excerpt|${ambiguous_excerpt}|${resolved_excerpt}"
    "minimum|${ambiguous_min}|${resolved_min}"
    "maximum|${ambiguous_max}|${resolved_max}"
    "unit|${ambiguous_unit}|${resolved_unit}")
  string(REPLACE "|" ";" parts "${pair}")
  list(GET parts 0 label)
  list(GET parts 1 left)
  list(GET parts 2 right)
  if(NOT left STREQUAL right)
    message(FATAL_ERROR
      "fixture question/trace mismatch for ${label}: '${left}' != '${right}'")
  endif()
endforeach()

cp_fixture_get(ambiguous_mandatory "${ambiguous}"
  "ambiguous mandatory flag" requirements 0 mandatory)
if(NOT ambiguous_mandatory)
  message(FATAL_ERROR "ambiguous mandatory flag must be true")
endif()

message(STATUS "PASS requirements fixtures")
