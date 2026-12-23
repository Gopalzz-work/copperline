# Demonstrate that the production evidence gate rejects missing or stale proof.
# The command, revision and mutated test reports are retained under OUT_DIR.

cmake_policy(SET CMP0054 NEW)
foreach(required MANIFEST EXPECTED_REVISION OUT_DIR OUT_JSON GATE_SCRIPT)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "production-evidence-test requires -D${required}=...")
  endif()
endforeach()
if(NOT EXISTS "${MANIFEST}")
  message(FATAL_ERROR "Missing baseline evidence manifest: ${MANIFEST}")
endif()
file(MAKE_DIRECTORY "${OUT_DIR}")

function(cp_escape out_var input)
  set(value "${input}")
  string(REPLACE "\\" "\\\\" value "${value}")
  string(REPLACE "\"" "\\\"" value "${value}")
  string(REPLACE "\n" "\\n" value "${value}")
  string(REPLACE "\r" "\\r" value "${value}")
  string(REPLACE "\t" "\\t" value "${value}")
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(cp_get out_var json key)
  string(JSON value ERROR_VARIABLE error GET "${json}" "${key}")
  if(NOT (error STREQUAL "" OR error STREQUAL "NOTFOUND"))
    message(FATAL_ERROR "Missing manifest field ${key}: ${error}")
  endif()
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(cp_write_manifest path revision command executable exe_sha tested_sha
         binding binding_sha report report_sha)
  cp_escape(schema_e "copperline.production-evidence.v1")
  cp_escape(revision_e "${revision}")
  cp_escape(command_e "${command}")
  cp_escape(executable_e "${executable}")
  cp_escape(exe_sha_e "${exe_sha}")
  cp_escape(tested_sha_e "${tested_sha}")
  cp_escape(binding_e "${binding}")
  cp_escape(binding_sha_e "${binding_sha}")
  cp_escape(report_e "${report}")
  cp_escape(report_sha_e "${report_sha}")
  file(WRITE "${path}" "{\n  \"schema\": \"${schema_e}\",\n  \"revision\": \"${revision_e}\",\n  \"command\": \"${command_e}\",\n  \"executable\": \"${executable_e}\",\n  \"executable_sha256\": \"${exe_sha_e}\",\n  \"tested_executable_sha256\": \"${tested_sha_e}\",\n  \"binding\": \"${binding_e}\",\n  \"binding_sha256\": \"${binding_sha_e}\",\n  \"report\": \"${report_e}\",\n  \"report_sha256\": \"${report_sha_e}\",\n  \"created_utc\": \"2026-01-01T00:00:00Z\"\n}\n")
endfunction()

function(cp_run_gate manifest_path result_path)
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DMODE=check"
      "-DMANIFEST=${manifest_path}"
      "-DEXPECTED_REVISION=${EXPECTED_REVISION}"
      "-DRESULT=${result_path}"
      -P "${GATE_SCRIPT}"
    RESULT_VARIABLE gate_exit
    OUTPUT_VARIABLE gate_out
    ERROR_VARIABLE gate_err
    TIMEOUT 30)
  set(GATE_EXIT "${gate_exit}" PARENT_SCOPE)
  set(GATE_OUTPUT "${gate_out}" PARENT_SCOPE)
  set(GATE_ERROR "${gate_err}" PARENT_SCOPE)
endfunction()

file(READ "${MANIFEST}" real_manifest)
cp_get(real_revision "${real_manifest}" "revision")
cp_get(real_command "${real_manifest}" "command")
cp_get(real_exe "${real_manifest}" "executable")
cp_get(real_exe_sha "${real_manifest}" "executable_sha256")
cp_get(real_tested_sha "${real_manifest}" "tested_executable_sha256")
cp_get(real_binding "${real_manifest}" "binding")
cp_get(real_binding_sha "${real_manifest}" "binding_sha256")
cp_get(real_report "${real_manifest}" "report")
cp_get(real_report_sha "${real_manifest}" "report_sha256")
if(NOT real_revision STREQUAL EXPECTED_REVISION)
  message(FATAL_ERROR "Baseline manifest revision ${real_revision} does not match ${EXPECTED_REVISION}")
endif()
file(READ "${real_report}" real_xml)
file(COPY_FILE "${real_report}" "${OUT_DIR}/baseline-junit.xml")
file(COPY_FILE "${MANIFEST}" "${OUT_DIR}/baseline-manifest.json")

set(proof_ok TRUE)
set(cases_body "")
set(summary_command "cmake -DMANIFEST=${MANIFEST} -DEXPECTED_REVISION=${EXPECTED_REVISION} -DOUT_DIR=${OUT_DIR} -DOUT_JSON=${OUT_JSON} -DGATE_SCRIPT=${GATE_SCRIPT} -P .github/checks/production-evidence-test.cmake")
if(DEFINED SUMMARY_COMMAND AND NOT "${SUMMARY_COMMAND}" STREQUAL "")
  set(summary_command "${SUMMARY_COMMAND}")
endif()

macro(cp_record_case case_name expected_reason manifest_path report_path case_dir)
  set(result_path "${case_dir}/gate-result.json")
  file(REMOVE "${result_path}")
  set(command_text "cmake -DMODE=check -DMANIFEST=${manifest_path} -DEXPECTED_REVISION=${EXPECTED_REVISION} -DRESULT=${result_path} -P ${GATE_SCRIPT}")
  cp_run_gate("${manifest_path}" "${result_path}")
  set(observed_reason "")
  set(observed_ok "false")
  if(EXISTS "${result_path}")
    file(READ "${result_path}" result_json)
    string(JSON reason_error ERROR_VARIABLE reason_error_var GET "${result_json}" "reason")
    if(reason_error_var STREQUAL "" OR reason_error_var STREQUAL "NOTFOUND")
      set(observed_reason "${reason_error}")
    endif()
    string(JSON ok_error ERROR_VARIABLE ok_error_var GET "${result_json}" "ok")
    if(ok_error_var STREQUAL "" OR ok_error_var STREQUAL "NOTFOUND")
      set(observed_ok "${ok_error}")
    endif()
  endif()
  set(case_ok FALSE)
  if("${case_name}" STREQUAL "positive")
    if("${GATE_EXIT}" STREQUAL "0" AND observed_ok STREQUAL "ON")
      set(case_ok TRUE)
    endif()
  else()
    if(NOT "${GATE_EXIT}" STREQUAL "0" AND observed_reason STREQUAL "${expected_reason}")
      set(case_ok TRUE)
    endif()
  endif()
  if(NOT case_ok)
    set(proof_ok FALSE)
  endif()
  cp_escape(name_e "${case_name}")
  cp_escape(command_e "${command_text}")
  cp_escape(expected_e "${expected_reason}")
  cp_escape(exit_e "${GATE_EXIT}")
  cp_escape(reason_e "${observed_reason}")
  cp_escape(ok_e "${case_ok}")
  cp_escape(manifest_e "${manifest_path}")
  cp_escape(report_e "${report_path}")
  if(ok_e STREQUAL "TRUE")
    set(ok_e "true")
  else()
    set(ok_e "false")
  endif()
  set(entry "{\"name\":\"${name_e}\",\"command\":\"${command_e}\",\"expected_reason\":\"${expected_e}\",\"exit_code\":\"${exit_e}\",\"reason\":\"${reason_e}\",\"passed\":${ok_e},\"manifest\":\"${manifest_e}\",\"report\":\"${report_e}\"}")
  if(cases_body STREQUAL "")
    set(cases_body "    ${entry}")
  else()
    string(APPEND cases_body ",\n    ${entry}")
  endif()
  if(case_ok)
    message(STATUS "PASS evidence proof ${case_name}")
  else()
    message(STATUS "FAIL evidence proof ${case_name}: exit=${GATE_EXIT} reason=${observed_reason}")
  endif()
endmacro()

# Positive case with the real evidence.
set(case_dir "${OUT_DIR}/positive")
file(MAKE_DIRECTORY "${case_dir}")
cp_record_case("positive" "" "${MANIFEST}" "${real_report}" "${case_dir}")

# Missing executable.
set(case_dir "${OUT_DIR}/missing_executable")
file(MAKE_DIRECTORY "${case_dir}")
cp_write_manifest("${case_dir}/manifest.json" "${real_revision}" "${real_command}"
  "${case_dir}/missing/copperline" "${real_exe_sha}" "${real_tested_sha}"
  "${real_binding}" "${real_binding_sha}" "${real_report}" "${real_report_sha}")
cp_record_case("missing_executable" "missing_executable"
  "${case_dir}/manifest.json" "${real_report}" "${case_dir}")

# Zero tests.
set(case_dir "${OUT_DIR}/zero_tests")
file(MAKE_DIRECTORY "${case_dir}")
file(WRITE "${case_dir}/junit.xml" "<testsuite name=\"mutated\" tests=\"0\" failures=\"0\" disabled=\"0\" skipped=\"0\"></testsuite>\n")
file(SHA256 "${case_dir}/junit.xml" zero_sha)
cp_write_manifest("${case_dir}/manifest.json" "${real_revision}" "${real_command}"
  "${real_exe}" "${real_exe_sha}" "${real_tested_sha}" "${real_binding}"
  "${real_binding_sha}" "${case_dir}/junit.xml" "${zero_sha}")
cp_record_case("zero_tests" "zero_tests" "${case_dir}/manifest.json"
  "${case_dir}/junit.xml" "${case_dir}")

# Missing mandatory case, once for each merged ticket's own case.
foreach(missing_pair IN ITEMS
    "missing_mandatory_case|circuit_builder_contract"
    "missing_requirements_case|installed_requirements_cli"
    "missing_part_case|installed_part_review"
    "missing_mcp_case|installed_mcp_session"
    "missing_stock_case|installed_stock"
    "missing_reference_case|installed_reference_review"
    "missing_import_case|installed_part_import")
  string(REPLACE "|" ";" missing_pair "${missing_pair}")
  list(GET missing_pair 0 missing_name)
  list(GET missing_pair 1 missing_test)
  set(case_dir "${OUT_DIR}/${missing_name}")
  file(MAKE_DIRECTORY "${case_dir}")
  string(REPLACE "name=\"${missing_test}\""
    "name=\"removed_mandatory_case\"" missing_xml "${real_xml}")
  if(missing_xml STREQUAL real_xml)
    message(FATAL_ERROR "Cannot create missing-mandatory-case mutation: ${missing_test}")
  endif()
  file(WRITE "${case_dir}/junit.xml" "${missing_xml}")
  file(SHA256 "${case_dir}/junit.xml" missing_sha)
  cp_write_manifest("${case_dir}/manifest.json" "${real_revision}" "${real_command}"
    "${real_exe}" "${real_exe_sha}" "${real_tested_sha}" "${real_binding}"
    "${real_binding_sha}" "${case_dir}/junit.xml" "${missing_sha}")
  cp_record_case("${missing_name}" "missing_mandatory_case"
    "${case_dir}/manifest.json" "${case_dir}/junit.xml" "${case_dir}")
endforeach()

# Skipped mandatory case.
set(case_dir "${OUT_DIR}/skipped_mandatory_case")
file(MAKE_DIRECTORY "${case_dir}")
string(REGEX REPLACE "(<testcase name=\"unit_requirements_json\"[^>]*)status=\"run\""
  "\\1status=\"disabled\"" skipped_xml "${real_xml}")
if(skipped_xml STREQUAL real_xml)
  message(FATAL_ERROR "Cannot create skipped-mandatory-case mutation")
endif()
file(WRITE "${case_dir}/junit.xml" "${skipped_xml}")
file(SHA256 "${case_dir}/junit.xml" skipped_sha)
cp_write_manifest("${case_dir}/manifest.json" "${real_revision}" "${real_command}"
  "${real_exe}" "${real_exe_sha}" "${real_tested_sha}" "${real_binding}"
  "${real_binding_sha}" "${case_dir}/junit.xml" "${skipped_sha}")
cp_record_case("skipped_mandatory_case" "skipped_mandatory_case"
  "${case_dir}/manifest.json" "${case_dir}/junit.xml" "${case_dir}")

# Failed case.
set(case_dir "${OUT_DIR}/failed_case")
file(MAKE_DIRECTORY "${case_dir}")
string(REGEX REPLACE "(<testcase name=\"unit_requirements_cli\"[^>]*)status=\"run\""
  "\\1status=\"fail\"" failed_xml "${real_xml}")
if(failed_xml STREQUAL real_xml)
  message(FATAL_ERROR "Cannot create failed-case mutation")
endif()
file(WRITE "${case_dir}/junit.xml" "${failed_xml}")
file(SHA256 "${case_dir}/junit.xml" failed_sha)
cp_write_manifest("${case_dir}/manifest.json" "${real_revision}" "${real_command}"
  "${real_exe}" "${real_exe_sha}" "${real_tested_sha}" "${real_binding}"
  "${real_binding_sha}" "${case_dir}/junit.xml" "${failed_sha}")
cp_record_case("failed_case" "failed_case" "${case_dir}/manifest.json"
  "${case_dir}/junit.xml" "${case_dir}")

# Stale evidence (different revision).
set(case_dir "${OUT_DIR}/stale_evidence")
file(MAKE_DIRECTORY "${case_dir}")
set(stale_revision "0000000000000000000000000000000000000000")
if(stale_revision STREQUAL real_revision)
  set(stale_revision "1111111111111111111111111111111111111111")
endif()
cp_write_manifest("${case_dir}/manifest.json" "${stale_revision}"
  "${real_command}" "${real_exe}" "${real_exe_sha}" "${real_tested_sha}"
  "${real_binding}" "${real_binding_sha}" "${real_report}" "${real_report_sha}")
cp_record_case("stale_evidence" "stale_evidence" "${case_dir}/manifest.json"
  "${real_report}" "${case_dir}")

# Absent evidence.
set(case_dir "${OUT_DIR}/absent_evidence")
file(MAKE_DIRECTORY "${case_dir}")
cp_record_case("absent_evidence" "absent_evidence"
  "${case_dir}/absent-manifest.json" "${real_report}" "${case_dir}")

# Executable binding mismatch between two valid, differing executables.
set(case_dir "${OUT_DIR}/executable_report_mismatch")
file(MAKE_DIRECTORY "${case_dir}")
get_filename_component(real_exe_ext "${real_exe}" EXT)
set(second_exe "${case_dir}/second-copperline${real_exe_ext}")
file(COPY_FILE "${real_exe}" "${second_exe}")
file(APPEND "${second_exe}" "\ncopperline-second-executable\n")
if(UNIX)
  file(CHMOD "${second_exe}" PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
execute_process(COMMAND "${second_exe}" --version
  RESULT_VARIABLE second_result OUTPUT_VARIABLE second_out
  ERROR_VARIABLE second_err TIMEOUT 10)
if(NOT "${second_result}" STREQUAL "0" OR NOT "${second_out}" MATCHES "^copperline ")
  message(FATAL_ERROR "Second valid executable did not run: ${second_result} ${second_out} ${second_err}")
endif()
file(SHA256 "${second_exe}" second_exe_sha)
if(second_exe_sha STREQUAL real_exe_sha)
  message(FATAL_ERROR "Second valid executable has the retained executable hash")
endif()
set(second_binding "${case_dir}/second-binding.sha256")
file(WRITE "${second_binding}" "${second_exe_sha}\n")
file(SHA256 "${second_binding}" second_binding_sha)
cp_write_manifest("${case_dir}/manifest.json" "${real_revision}" "${real_command}"
  "${real_exe}" "${real_exe_sha}" "${second_exe_sha}"
  "${second_binding}" "${second_binding_sha}" "${real_report}" "${real_report_sha}")
cp_record_case("executable_report_mismatch" "executable_report_mismatch"
  "${case_dir}/manifest.json" "${real_report}" "${case_dir}")

# A seeded gate result must not be reused when the gate exits without writing.
set(case_dir "${OUT_DIR}/stale_gate_result")
file(MAKE_DIRECTORY "${case_dir}")
set(interrupted_gate "${case_dir}/interrupted-gate.cmake")
file(WRITE "${interrupted_gate}" "message(FATAL_ERROR \"Simulated gate interruption before result write.\")\n")
file(WRITE "${case_dir}/gate-result.json" "{\"schema\":\"copperline.production-evidence-check.v1\",\"ok\":false,\"reason\":\"missing_executable\",\"message\":\"stale\"}\n")
set(saved_gate_script "${GATE_SCRIPT}")
set(GATE_SCRIPT "${interrupted_gate}")
cp_record_case("stale_gate_result" "" "${real_manifest}" "${real_report}" "${case_dir}")
set(GATE_SCRIPT "${saved_gate_script}")
if(EXISTS "${case_dir}/gate-result.json")
  set(proof_ok FALSE)
  message(STATUS "FAIL evidence proof stale_gate_result: stale result file remains")
endif()

cp_escape(revision_e "${real_revision}")
cp_escape(command_e "${summary_command}")
cp_escape(ok_e "${proof_ok}")
if(proof_ok)
  set(ok_text "true")
else()
  set(ok_text "false")
endif()
file(WRITE "${OUT_JSON}" "{\n  \"schema\": \"copperline.production-failure-proofs.v1\",\n  \"ok\": ${ok_text},\n  \"revision\": \"${revision_e}\",\n  \"command\": \"${command_e}\",\n  \"gate_script\": \"${GATE_SCRIPT}\",\n  \"baseline_report\": \"${OUT_DIR}/baseline-junit.xml\",\n  \"cases\": [\n${cases_body}\n  ]\n}\n")
if(NOT proof_ok)
  message(FATAL_ERROR "Production evidence failure demonstrations did not all pass. See ${OUT_JSON}")
endif()
message(STATUS "PASS production evidence failure proofs: ${OUT_JSON}")
