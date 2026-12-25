# Require a non-empty CTest JUnit report to contain every mandatory case once
# with status "run", no failures, no errors and no skipped tests.
# Usage:
#   cmake -DJUNIT=<file> -DPLATFORM=posix|windows [-DSYNTHETIC_ONLY=ON]
#         [-DRESULT=<json>] -P .github/checks/check-junit.cmake

cmake_policy(SET CMP0054 NEW)
if(NOT DEFINED JUNIT OR "${JUNIT}" STREQUAL "")
  message(FATAL_ERROR "JUNIT is required")
endif()
if(NOT DEFINED PLATFORM OR NOT (PLATFORM STREQUAL "posix" OR PLATFORM STREQUAL "windows"))
  message(FATAL_ERROR "PLATFORM must be posix or windows")
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../engine/tests/required_cases.cmake")
if(PLATFORM STREQUAL "windows")
  set(required_cases ${CP_MANDATORY_CASES_WINDOWS})
else()
  set(required_cases ${CP_MANDATORY_CASES_POSIX})
endif()
if(DEFINED SYNTHETIC_ONLY AND SYNTHETIC_ONLY)
  list(REMOVE_ITEM required_cases installed_real_kicad
    installed_roundtrip_real_kicad installed_roundtrip_connectivity_real_kicad
    installed_unicode_texts_real_kicad installed_real_part_evidence
    installed_schematic_real_kicad installed_schematic_real_local
    installed_schematic_real_numbers installed_schematic_real_detail installed_schematic_real_overview installed_relayout_real_kicad
    installed_schematic_real_check
    installed_constraints_real_kicad
    installed_simulate_real
    installed_variation_real
    installed_eval_real_kicad installed_findings_real_kicad installed_states_real_kicad installed_files_real_kicad
    installed_upgrade_real_kicad
    installed_native_real_kicad
    installed_schematic_real_drawings)
endif()

function(cp_escape out_var input)
  set(value "${input}")
  string(REPLACE "\\" "\\\\" value "${value}")
  string(REPLACE "\"" "\\\"" value "${value}")
  string(REPLACE "\n" "\\n" value "${value}")
  string(REPLACE "\r" "\\r" value "${value}")
  string(REPLACE "\t" "\\t" value "${value}")
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(cp_write_result ok reason message)
  cp_escape(reason_e "${reason}")
  cp_escape(message_e "${message}")
  set(text "{\"schema\":\"copperline.junit-check.v1\",\"ok\":${ok},\"reason\":\"${reason_e}\",\"message\":\"${message_e}\"}\n")
  if(DEFINED RESULT AND NOT "${RESULT}" STREQUAL "")
    file(WRITE "${RESULT}" "${text}")
  endif()
endfunction()

function(cp_fail reason message)
  cp_write_result("false" "${reason}" "${message}")
  message(FATAL_ERROR "JUnit check failed (${reason}): ${message}")
endfunction()

if(NOT EXISTS "${JUNIT}" OR IS_DIRECTORY "${JUNIT}")
  cp_fail("absent_evidence" "Test report is missing: ${JUNIT}")
endif()
file(SIZE "${JUNIT}" junit_size)
if(junit_size EQUAL 0)
  cp_fail("empty_report" "Test report is empty: ${JUNIT}")
endif()
file(READ "${JUNIT}" xml)

string(REGEX MATCH "<testsuite[^>]*>" suite_tag "${xml}")
if(suite_tag STREQUAL "")
  cp_fail("invalid_evidence" "Test report has no testsuite element: ${JUNIT}")
endif()
if("${suite_tag}" MATCHES "tests=\"0\"")
  cp_fail("zero_tests" "Test report declares zero tests: ${JUNIT}")
endif()
set(reported_tests "0")
if("${suite_tag}" MATCHES "tests=\"([0-9]+)\"")
  set(reported_tests "${CMAKE_MATCH_1}")
endif()
string(REGEX MATCHALL "<testcase[^>]*>" case_tags "${xml}")
list(LENGTH case_tags case_count)
if(case_count EQUAL 0 OR reported_tests EQUAL 0)
  cp_fail("zero_tests" "Test report contains zero test cases: ${JUNIT}")
endif()
if(NOT "${reported_tests}" STREQUAL "${case_count}")
  cp_fail("invalid_evidence"
    "Test report tests attribute (${reported_tests}) does not match testcase count (${case_count}).")
endif()
string(FIND "${xml}" "<failure" failure_pos)
string(FIND "${xml}" "<error" error_pos)
string(FIND "${xml}" "<skipped" skipped_pos)
if(NOT failure_pos EQUAL -1 OR NOT error_pos EQUAL -1)
  cp_fail("failed_case" "Test report contains a failure or error element.")
endif()
if(NOT skipped_pos EQUAL -1)
  cp_fail("skipped_case" "Test report contains a skipped test.")
endif()

set(failed_names "")
foreach(tag IN LISTS case_tags)
  set(name "__MISSING__")
  set(status "__MISSING__")
  if("${tag}" MATCHES "name=\"([^\"]*)\"")
    set(name "${CMAKE_MATCH_1}")
  endif()
  if("${tag}" MATCHES "status=\"([^\"]*)\"")
    set(status "${CMAKE_MATCH_1}")
  endif()
  if(name STREQUAL "__MISSING__" OR status STREQUAL "__MISSING__")
    cp_fail("invalid_evidence" "Test case is missing name or status: ${tag}")
  endif()
  if(NOT status STREQUAL "run")
    list(APPEND failed_names "${name}:${status}")
  endif()
endforeach()

foreach(required IN LISTS required_cases)
  set(matches 0)
  set(required_status "")
  foreach(tag IN LISTS case_tags)
    if("${tag}" MATCHES "name=\"([^\"]*)\"")
      set(name "${CMAKE_MATCH_1}")
      if(name STREQUAL required)
        math(EXPR matches "${matches}+1")
        if("${tag}" MATCHES "status=\"([^\"]*)\"")
          set(required_status "${CMAKE_MATCH_1}")
        endif()
      endif()
    endif()
  endforeach()
  if(matches EQUAL 0)
    cp_fail("missing_mandatory_case" "Mandatory test case is missing: ${required}")
  endif()
  if(matches GREATER 1)
    cp_fail("duplicate_mandatory_case"
      "Mandatory test case appears more than once: ${required}")
  endif()
  if(NOT required_status STREQUAL "run")
    cp_fail("skipped_mandatory_case"
      "Mandatory test case did not run: ${required} (${required_status})")
  endif()
endforeach()
if(NOT failed_names STREQUAL "")
  cp_fail("failed_case" "Test cases did not run or pass: ${failed_names}")
endif()

cp_write_result("true" "" "All mandatory cases ran and passed (${case_count} tests).")
message(STATUS "PASS JUnit check: ${JUNIT} (${case_count} tests)")
