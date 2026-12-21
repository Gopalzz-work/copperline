# Check or record evidence for the production inspection target.
# Usage:
#   cmake -DMODE=record -DEXE=... -DREPORT=... -DBINDING=... -DMANIFEST=... \
#         -DREVISION=... [-DCOMMAND_TEXT=...] -P .github/checks/production-evidence.cmake
#   cmake -DMODE=check -DMANIFEST=... -DEXPECTED_REVISION=... [-DRESULT=...] \
#         -P .github/checks/production-evidence.cmake

if(NOT DEFINED MODE)
  message(FATAL_ERROR "MODE is required")
endif()

set(EVIDENCE_SCHEMA "copperline.production-evidence.v1")
set(REQUIRED_CASES
  production_install
  production_cleanup
  unit_path_join
  unit_json_scan
  unit_requirements
  unit_requirements_json
  unit_requirements_operation
  unit_requirements_cli
  unit_requirements_fixtures
  unit_requirements_operation_fixtures
  installed_inspect_synthetic
  installed_tested_builds
  installed_input_preservation
  installed_s6_missing_cli
  installed_s6_unsupported_version
  installed_s6_missing_symbols
  installed_s6_missing_footprints
  installed_s6_unreadable_libraries
  installed_k1_recorded_selection
  installed_k1_recorded_missing
  installed_k1_ambiguous
  installed_invalid_input
  installed_limits
  installed_unsupported_format
  installed_timeout
  installed_external_tool_failure
  installed_subprocess_capture
  installed_temp_confinement
  installed_settings
  installed_requirements_cli
  installed_posix_descriptors
  installed_real_kicad
  unit_cmake_config
  unit_posix_faults
)
if(WIN32)
  list(REMOVE_ITEM REQUIRED_CASES installed_posix_descriptors unit_posix_faults)
  list(APPEND REQUIRED_CASES unit_win32_faults)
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
  set(text "{\"schema\":\"copperline.production-evidence-check.v1\",\"ok\":${ok},\"reason\":\"${reason_e}\",\"message\":\"${message_e}\"}\n")
  if(DEFINED RESULT AND NOT "${RESULT}" STREQUAL "")
    file(WRITE "${RESULT}" "${text}")
  endif()
endfunction()

function(cp_fail reason message)
  cp_write_result("false" "${reason}" "${message}")
  message(FATAL_ERROR "Production evidence check failed (${reason}): ${message}")
endfunction()

function(cp_json_get out_var json)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(NOT (error STREQUAL "" OR error STREQUAL "NOTFOUND"))
    set(${out_var} "__MISSING__" PARENT_SCOPE)
    return()
  endif()
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(cp_attr out_var tag attribute)
  set(value "__MISSING__")
  if("${tag}" MATCHES "${attribute}=\"([^\"]*)\"")
    set(value "${CMAKE_MATCH_1}")
  endif()
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

if(MODE STREQUAL "record")
  foreach(required EXE REPORT BINDING MANIFEST REVISION)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
      message(FATAL_ERROR "record requires -D${required}=...")
    endif()
  endforeach()
  if(NOT EXISTS "${EXE}" OR IS_DIRECTORY "${EXE}")
    cp_fail("missing_executable" "Installed executable is missing: ${EXE}")
  endif()
  if(NOT EXISTS "${REPORT}" OR IS_DIRECTORY "${REPORT}")
    cp_fail("absent_evidence" "Test report is missing: ${REPORT}")
  endif()
  if(NOT EXISTS "${BINDING}" OR IS_DIRECTORY "${BINDING}")
    cp_fail("absent_evidence" "Executable binding is missing: ${BINDING}")
  endif()
  file(READ "${BINDING}" binding_text)
  string(STRIP "${binding_text}" tested_sha)
  string(LENGTH "${tested_sha}" tested_sha_len)
  if(NOT tested_sha MATCHES "^[0-9a-f]+$" OR NOT tested_sha_len EQUAL 64)
    cp_fail("invalid_evidence" "Executable binding does not contain a SHA256 digest: ${BINDING}")
  endif()
  get_filename_component(exe_abs "${EXE}" ABSOLUTE)
  get_filename_component(report_abs "${REPORT}" ABSOLUTE)
  get_filename_component(binding_abs "${BINDING}" ABSOLUTE)
  file(SHA256 "${exe_abs}" exe_sha)
  file(SHA256 "${report_abs}" report_sha)
  file(SHA256 "${binding_abs}" binding_sha)
  if(NOT tested_sha STREQUAL exe_sha)
    cp_fail("executable_report_mismatch" "Executable binding does not match the tested executable: ${tested_sha} != ${exe_sha}")
  endif()
  string(TIMESTAMP created_utc "%Y-%m-%dT%H:%M:%SZ" UTC)
  set(command_text "ctest --no-tests=error --output-on-failure --output-junit ${report_abs}")
  if(DEFINED COMMAND_TEXT AND NOT "${COMMAND_TEXT}" STREQUAL "")
    set(command_text "${COMMAND_TEXT}")
  endif()
  cp_escape(schema_e "${EVIDENCE_SCHEMA}")
  cp_escape(revision_e "${REVISION}")
  cp_escape(command_e "${command_text}")
  cp_escape(exe_e "${exe_abs}")
  cp_escape(exe_sha_e "${exe_sha}")
  cp_escape(tested_sha_e "${tested_sha}")
  cp_escape(binding_e "${binding_abs}")
  cp_escape(binding_sha_e "${binding_sha}")
  cp_escape(report_e "${report_abs}")
  cp_escape(report_sha_e "${report_sha}")
  cp_escape(created_e "${created_utc}")
  file(WRITE "${MANIFEST}" "{\n  \"schema\": \"${schema_e}\",\n  \"revision\": \"${revision_e}\",\n  \"command\": \"${command_e}\",\n  \"executable\": \"${exe_e}\",\n  \"executable_sha256\": \"${exe_sha_e}\",\n  \"tested_executable_sha256\": \"${tested_sha_e}\",\n  \"binding\": \"${binding_e}\",\n  \"binding_sha256\": \"${binding_sha_e}\",\n  \"report\": \"${report_e}\",\n  \"report_sha256\": \"${report_sha_e}\",\n  \"created_utc\": \"${created_e}\"\n}\n")
  message(STATUS "Recorded production evidence for ${REVISION}: ${MANIFEST}")
  return()
endif()

if(NOT MODE STREQUAL "check")
  message(FATAL_ERROR "Unknown MODE: ${MODE}")
endif()

if(NOT DEFINED MANIFEST OR "${MANIFEST}" STREQUAL ""
   OR NOT DEFINED EXPECTED_REVISION OR "${EXPECTED_REVISION}" STREQUAL "")
  cp_fail("invalid_arguments" "check requires -DMANIFEST=... and -DEXPECTED_REVISION=...")
endif()
if(NOT EXISTS "${MANIFEST}" OR IS_DIRECTORY "${MANIFEST}")
  cp_fail("absent_evidence" "Required production evidence manifest is absent: ${MANIFEST}")
endif()
file(READ "${MANIFEST}" manifest)

cp_json_get(schema "${manifest}" "schema")
cp_json_get(revision "${manifest}" "revision")
cp_json_get(command "${manifest}" "command")
cp_json_get(executable "${manifest}" "executable")
cp_json_get(manifest_exe_sha "${manifest}" "executable_sha256")
cp_json_get(manifest_tested_sha "${manifest}" "tested_executable_sha256")
cp_json_get(binding "${manifest}" "binding")
cp_json_get(manifest_binding_sha "${manifest}" "binding_sha256")
cp_json_get(report "${manifest}" "report")
cp_json_get(manifest_report_sha "${manifest}" "report_sha256")
if(NOT schema STREQUAL EVIDENCE_SCHEMA
   OR revision STREQUAL "__MISSING__"
   OR command STREQUAL "__MISSING__"
   OR executable STREQUAL "__MISSING__"
   OR manifest_exe_sha STREQUAL "__MISSING__"
   OR manifest_tested_sha STREQUAL "__MISSING__"
   OR binding STREQUAL "__MISSING__"
   OR manifest_binding_sha STREQUAL "__MISSING__"
   OR report STREQUAL "__MISSING__"
   OR manifest_report_sha STREQUAL "__MISSING__")
  cp_fail("invalid_evidence" "Production evidence manifest is malformed or uses an unknown schema.")
endif()
if(NOT revision STREQUAL EXPECTED_REVISION)
  cp_fail("stale_evidence" "Evidence revision ${revision} does not match candidate ${EXPECTED_REVISION}.")
endif()
if(NOT EXISTS "${executable}" OR IS_DIRECTORY "${executable}")
  cp_fail("missing_executable" "Installed executable is absent: ${executable}")
endif()
file(SHA256 "${executable}" actual_exe_sha)
if(NOT actual_exe_sha STREQUAL manifest_exe_sha)
  cp_fail("stale_evidence" "Installed executable changed after evidence was recorded.")
endif()
execute_process(COMMAND "${executable}" --version
  RESULT_VARIABLE version_result OUTPUT_VARIABLE version_out ERROR_VARIABLE version_err TIMEOUT 10)
if(NOT "${version_result}" STREQUAL "0" OR NOT "${version_out}" MATCHES "^copperline ")
  cp_fail("missing_executable" "Installed executable did not run: ${version_out} ${version_err}")
endif()
if(NOT EXISTS "${binding}" OR IS_DIRECTORY "${binding}")
  cp_fail("absent_evidence" "Executable binding is absent: ${binding}")
endif()
file(SHA256 "${binding}" actual_binding_sha)
if(NOT actual_binding_sha STREQUAL manifest_binding_sha)
  cp_fail("stale_evidence" "Executable binding changed after evidence was recorded.")
endif()
file(READ "${binding}" binding_text)
string(STRIP "${binding_text}" binding_digest)
string(LENGTH "${binding_digest}" binding_len)
if(NOT binding_len EQUAL 64 OR NOT binding_digest MATCHES "^[0-9a-f]+$"
   OR NOT manifest_tested_sha STREQUAL manifest_exe_sha
   OR NOT manifest_tested_sha STREQUAL actual_exe_sha
   OR NOT binding_digest STREQUAL manifest_tested_sha)
  cp_fail("executable_report_mismatch" "Test report binding does not match the retained executable.")
endif()
if(NOT EXISTS "${report}" OR IS_DIRECTORY "${report}")
  cp_fail("absent_evidence" "Required test report is absent: ${report}")
endif()
file(SHA256 "${report}" actual_report_sha)
if(NOT actual_report_sha STREQUAL manifest_report_sha)
  cp_fail("stale_evidence" "Test report changed after evidence was recorded.")
endif()

file(READ "${report}" xml)
string(REGEX MATCH "<testsuite[^>]*>" suite_tag "${xml}")
if(suite_tag STREQUAL "")
  cp_fail("invalid_evidence" "Test report does not contain a testsuite element.")
endif()
cp_attr(reported_tests "${suite_tag}" "tests")
if(reported_tests STREQUAL "__MISSING__")
  set(reported_tests "0")
endif()
string(REGEX MATCHALL "<testcase[^>]*>" case_tags "${xml}")
list(LENGTH case_tags case_count)
if("${reported_tests}" STREQUAL "0" OR case_count EQUAL 0)
  cp_fail("zero_tests" "Production test report contains zero tests.")
endif()
if(NOT "${reported_tests}" STREQUAL "${case_count}")
  cp_fail("invalid_evidence" "Test report tests attribute (${reported_tests}) does not match testcase count (${case_count}).")
endif()

set(failed_names "")
set(skipped_names "")
foreach(tag IN LISTS case_tags)
  cp_attr(name "${tag}" "name")
  cp_attr(status "${tag}" "status")
  if(name STREQUAL "__MISSING__" OR status STREQUAL "__MISSING__")
    cp_fail("invalid_evidence" "Test case is missing name or status.")
  endif()
  if(status STREQUAL "fail" OR status STREQUAL "error")
    list(APPEND failed_names "${name}")
  elseif(NOT status STREQUAL "run")
    list(APPEND skipped_names "${name}")
  endif()
endforeach()
string(FIND "${xml}" "<failure" failure_pos)
string(FIND "${xml}" "<error" error_pos)
string(FIND "${xml}" "<skipped" skipped_pos)
if(NOT failure_pos EQUAL -1 OR NOT error_pos EQUAL -1)
  cp_fail("failed_case" "Production test report contains a failure or error element.")
endif()
if(NOT skipped_pos EQUAL -1)
  cp_fail("skipped_case" "Production test report contains a skipped test.")
endif()

foreach(required IN LISTS REQUIRED_CASES)
  set(matches 0)
  set(required_status "")
  foreach(tag IN LISTS case_tags)
    cp_attr(name "${tag}" "name")
    if(name STREQUAL required)
      math(EXPR matches "${matches}+1")
      cp_attr(required_status "${tag}" "status")
    endif()
  endforeach()
  if(matches EQUAL 0)
    cp_fail("missing_mandatory_case" "Mandatory production case is missing: ${required}")
  endif()
  if(matches GREATER 1)
    cp_fail("invalid_evidence" "Mandatory production case appears more than once: ${required}")
  endif()
  if(required_status STREQUAL "fail" OR required_status STREQUAL "error")
    cp_fail("failed_case" "Mandatory production case failed: ${required}")
  endif()
  if(NOT required_status STREQUAL "run")
    cp_fail("skipped_mandatory_case" "Mandatory production case did not run: ${required}")
  endif()
endforeach()
if(NOT "${failed_names}" STREQUAL "")
  cp_fail("failed_case" "Production test cases failed: ${failed_names}")
endif()
if(NOT "${skipped_names}" STREQUAL "")
  cp_fail("skipped_case" "Production test cases did not run: ${skipped_names}")
endif()

cp_write_result("true" "" "All mandatory production tests ran and passed for ${EXPECTED_REVISION}.")
message(STATUS "PASS production evidence for ${EXPECTED_REVISION}")
