cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
include("${SCRIPTS}/nested_build.cmake")

# Qualification and K2 data-only tested build acceptance.
# 1. A candidate engine built only with reviewed profile data accepts a new
#    compatible commit while the default installed engine still rejects it
#    after a successful version probe.
# 2. The qualification harness runs compatible, wrong library fingerprint and
#    failing prerelease candidates in separate workspaces and records exact
#    builds, installer hashes, library fingerprints and per-operation results.
# 3. Missing required results, tampered fixtures and unknown fixtures block
#    qualification. Current CLI continues to work and source is unchanged.
set(base "${WORK}/qualification")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

if(NOT DEFINED ENGINE_WRAPPER OR "${ENGINE_WRAPPER}" STREQUAL ""
   OR NOT EXISTS "${ENGINE_WRAPPER}")
  message(FATAL_ERROR "installed_qualification requires ENGINE_WRAPPER")
endif()

find_program(NINJA_EXE ninja)
if(NOT NINJA_EXE)
  message(FATAL_ERROR "installed_qualification requires ninja")
endif()

set(official "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
set(ubuntu "0000000000000000000000000000000000000000")

# Pick a reviewed candidate commit that the current default profile does not
# already list, so the K2 negative proof stays valid as the list grows.
file(READ "${SOURCE_DIR}/profiles/kicad-10-builds.json" default_profile_json)
string(JSON default_build_count ERROR_VARIABLE default_count_error LENGTH
  "${default_profile_json}" "builds")
if(NOT default_count_error STREQUAL "" AND NOT default_count_error STREQUAL "NOTFOUND")
  message(FATAL_ERROR "Cannot count default profile builds: ${default_count_error}")
endif()
set(default_builds "")
if(default_build_count GREATER 0)
  math(EXPR default_last "${default_build_count}-1")
  foreach(index RANGE 0 ${default_last})
    string(JSON listed_commit GET "${default_profile_json}" "builds" ${index})
    list(APPEND default_builds "${listed_commit}")
  endforeach()
endif()
list(FIND default_builds "${official}" official_index)
if(official_index EQUAL -1)
  message(FATAL_ERROR "default profile lost the official build")
endif()
list(FIND default_builds "${ubuntu}" ubuntu_index)
if(ubuntu_index EQUAL -1)
  message(FATAL_ERROR "default profile lost the Ubuntu package build")
endif()
set(candidate "")
foreach(suffix 01 02 03 04 05 06 07 08)
  set(try "abcdef0123456789abcdef0123456789abcdef${suffix}")
  list(FIND default_builds "${try}" existing)
  if(existing EQUAL -1)
    set(candidate "${try}")
    break()
  endif()
endforeach()
if(candidate STREQUAL "")
  message(FATAL_ERROR "No unused candidate commit is available for K2")
endif()

# Fixture sources must stay unchanged through the whole qualification run.
cp_snapshot("${FIXTURES}/inspect-mini" fixtures_before)
cp_snapshot("${SOURCE_DIR}/engine/src" source_before)
cp_snapshot("${SOURCE_DIR}/profiles" profiles_before)
file(SHA256 "${SOURCE_DIR}/fixtures/qualification.json" manifest_sha)

# Candidate profile data: the only declared input change for K2.
set(candidate_profile "${base}/candidate-profile.json")
file(WRITE "${candidate_profile}" "{
  \"schema\": \"copperline.kicad-builds.v1\",
  \"adapter\": \"kicad\",
  \"profile_id\": \"kicad-10\",
  \"version\": \"10.0.9\",
  \"builds\": [
    \"${official}\",
    \"${ubuntu}\",
    \"${candidate}\"
  ],
  \"earlier\": [
    {
      \"version\": \"10.0.8\",
      \"builds\": [
        \"e432beac2668303194ba2040274f9e5efe773fc0\",
        \"${ubuntu}\"
      ]
    }
  ]
}
")

set(candidate_build "${base}/candidate-engine")
set(sanitizer_options "")
if(NOT "${SANITIZER_FLAGS}" STREQUAL "")
  set(sanitizer_options "-DCMAKE_C_COMPILER=${SANITIZER_COMPILER}"
    "-DCMAKE_C_FLAGS=${SANITIZER_FLAGS}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${candidate_build}"
    -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
    -DCOPPERLINE_REAL_KICAD_TESTS=OFF
    "-DCOPPERLINE_KICAD_BUILDS_FILE=${candidate_profile}"
    ${sanitizer_options} ${nested_options}
  RESULT_VARIABLE config_res
  OUTPUT_VARIABLE config_out
  ERROR_VARIABLE config_err
  TIMEOUT 120)
if(NOT config_res EQUAL 0)
  message(FATAL_ERROR "Candidate engine configure failed: ${config_out} ${config_err}")
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" --build "${candidate_build}" --target copperline
  RESULT_VARIABLE build_res
  OUTPUT_VARIABLE build_out
  ERROR_VARIABLE build_err
  TIMEOUT 240)
if(NOT build_res EQUAL 0)
  message(FATAL_ERROR "Candidate engine build failed: ${build_out} ${build_err}")
endif()
set(CANDIDATE_ENGINE "${candidate_build}/copperline${EXE_SUFFIX}")
if(NOT EXISTS "${CANDIDATE_ENGINE}")
  message(FATAL_ERROR "Candidate engine executable is missing: ${CANDIDATE_ENGINE}")
endif()
cp_expect_few_objects("${candidate_build}")

# The candidate engine used only profile data, not engine source changes.
cp_snapshot("${SOURCE_DIR}/engine/src" source_after)
cp_assert_unchanged("${source_before}" "${source_after}" "K2 engine source")
cp_snapshot("${SOURCE_DIR}/profiles" profiles_after)
cp_assert_unchanged("${profiles_before}" "${profiles_after}" "K2 default profile data")

# Stub toolchains and library shares.
set(cur_stub "${base}/current-stub")
set(cand_stub "${base}/candidate-stub")
set(prerelease_stub "${base}/prerelease-stub")
cp_install_stub("${cur_stub}" "10.0.9" "${official}")
cp_install_stub("${cand_stub}" "10.0.9" "${candidate}")
cp_install_stub("${prerelease_stub}" "10.0.10" "${candidate}")
set(cur_cli "${cur_stub}/bin/kicad-cli${EXE_SUFFIX}")
set(cand_cli "${cand_stub}/bin/kicad-cli${EXE_SUFFIX}")
set(pre_cli "${prerelease_stub}/bin/kicad-cli${EXE_SUFFIX}")
set(cur_share "${cur_stub}/share/kicad")
set(cand_share "${cand_stub}/share/kicad")
set(pre_share "${prerelease_stub}/share/kicad")

# Wrong library fingerprint candidate (valid format, different bytes).
set(wrong_stub "${base}/wrong-fingerprint-stub")
cp_install_stub("${wrong_stub}" "10.0.9" "${candidate}")
file(APPEND "${wrong_stub}/share/kicad/template/sym-lib-table" "\n")
set(wrong_share "${wrong_stub}/share/kicad")
set(wrong_cli "${wrong_stub}/bin/kicad-cli${EXE_SUFFIX}")

# A project path and empty environment for direct CLI calls.
set(empty_dir "${base}/empty")
file(MAKE_DIRECTORY "${empty_dir}")

function(cp_run_qualify label engine candidate_engine cli share cand_cli cand_share
         fixture_id fixture_root report_path work_path out_exit)
  file(REMOVE "${report_path}")
  file(REMOVE_RECURSE "${work_path}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DENGINE_CURRENT=${engine}"
      "-DENGINE_CANDIDATE=${candidate_engine}"
      "-DCURRENT_CLI=${cli}"
      "-DCURRENT_SHARE=${share}"
      "-DCANDIDATE_CLI=${cand_cli}"
      "-DCANDIDATE_SHARE=${cand_share}"
      "-DFIXTURE_MANIFEST=${SOURCE_DIR}/fixtures/qualification.json"
      "-DFIXTURE_ID=${fixture_id}"
      "-DFIXTURE_ROOT=${fixture_root}"
      "-DWORK_ROOT=${work_path}"
      "-DOUT_JSON=${report_path}"
      -P "${SOURCE_DIR}/.github/checks/qualify.cmake"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    TIMEOUT 180)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Qualification runner failed for ${label} (${result}): ${out} ${err}")
  endif()
  if(NOT EXISTS "${report_path}")
    message(FATAL_ERROR "Qualification runner did not write the report: ${label}")
  endif()
  set(${out_exit} "${result}" PARENT_SCOPE)
endfunction()

function(cp_run_gate label report_path result_path expect_success)
  file(REMOVE "${result_path}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DREPORT=${report_path}"
      "-DRESULT=${result_path}"
      "-DEXPECTED_FIXTURE_MANIFEST_SHA256=${manifest_sha}"
      "-DEXPECTED_FIXTURE_ID=inspect-mini"
      -P "${SOURCE_DIR}/.github/checks/qualification-gate.cmake"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err
    TIMEOUT 60)
  if(expect_success AND NOT result EQUAL 0)
    message(FATAL_ERROR "Qualification gate unexpectedly rejected ${label}: ${out} ${err}")
  endif()
  if(NOT expect_success AND result EQUAL 0)
    message(FATAL_ERROR "Qualification gate unexpectedly accepted ${label}")
  endif()
  if(NOT EXISTS "${result_path}")
    message(FATAL_ERROR "Qualification gate wrote no result for ${label}")
  endif()
  file(READ "${result_path}" gate_json)
  set(GATE_RESULT_JSON "${gate_json}" PARENT_SCOPE)
endfunction()

function(cp_make_engine_wrapper out_path real_engine mode)
  file(REMOVE "${out_path}" "${out_path}.conf")
  file(COPY_FILE "${ENGINE_WRAPPER}" "${out_path}" ONLY_IF_DIFFERENT)
  if(UNIX)
    file(CHMOD "${out_path}" PERMISSIONS
      OWNER_READ OWNER_WRITE OWNER_EXECUTE
      GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
  endif()
  file(WRITE "${out_path}.conf" "${real_engine}\n${mode}\n")
endfunction()

# K2: the default engine still rejects a successful version probe that is not
# in the reviewed tested-build list, and never rewrites the project.
cp_prepare_project("${base}/k2-project")
cp_snapshot("${base}/k2-project" k2_before)
cp_run("${base}" k2_out k2_err k2_res
  "${CMAKE_COMMAND}" -E env
  "PATH=${empty_dir}" "ProgramFiles=${empty_dir}"
  "KICAD_CLI=${cand_cli}" "KICAD_SHARE=${cand_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/k2-project" --part R1)
cp_expect_error("${k2_res}" "${k2_out}" "7" "environment" "unsupported_version"
  "K2 unlisted candidate rejected by default engine")
cp_json_find_cli(k2_idx "${k2_out}" "/candidate-stub/bin/kicad-cli")
if(k2_idx LESS 0)
  message(FATAL_ERROR "K2 candidate build was not probed and reported as available")
endif()
cp_json_assert_eq("${k2_out}" "${candidate}" "K2 probed commit" "toolchain" "available" ${k2_idx} "commit")
cp_snapshot("${base}/k2-project" k2_after)
cp_assert_unchanged("${k2_before}" "${k2_after}" "K2 rejected candidate project preservation")

# The candidate engine built only with candidate profile data accepts it and
# reports the exact selected build.
set(q1_report "${base}/q1-report.json")
cp_run_qualify("compatible" "${CLI}" "${CANDIDATE_ENGINE}" "${cur_cli}" "${cur_share}"
  "${cand_cli}" "${cand_share}" "inspect-mini" "${FIXTURES}" "${q1_report}"
  "${base}/q1-work" q1_res)
cp_run_gate("compatible" "${q1_report}" "${base}/q1-gate.json" TRUE)
file(READ "${q1_report}" q1_json)
cp_json_assert_eq("${q1_json}" "copperline.qualification.v1" "qualification schema" "schema")
cp_json_assert_eq("${q1_json}" "inspect-mini" "qualification fixture" "fixture" "id")
cp_json_assert_eq("${q1_json}" "${manifest_sha}" "qualification manifest hash" "fixture" "manifest_sha256")
cp_json_assert_eq("${q1_json}" "10.0.9+${official}" "current exact build" "current" "build" "exact_build")
cp_json_assert_eq("${q1_json}" "10.0.9+${candidate}" "candidate exact build" "candidate" "build" "exact_build")
cp_json_assert_eq("${q1_json}" "fnv1a64:017782bc0b8fe57c" "current symbols fingerprint"
  "current" "library_fingerprints" "symbols")
cp_json_assert_eq("${q1_json}" "fnv1a64:ac4e8c6b11d70a54" "current footprints fingerprint"
  "current" "library_fingerprints" "footprints")
cp_json_assert_eq("${q1_json}" "fnv1a64:017782bc0b8fe57c" "candidate symbols fingerprint"
  "candidate" "library_fingerprints" "symbols")
cp_json_assert_eq("${q1_json}" "fnv1a64:ac4e8c6b11d70a54" "candidate footprints fingerprint"
  "candidate" "library_fingerprints" "footprints")
cp_json_assert_eq("${q1_json}" "qualified_for_data_only_proposal" "compatible qualification"
  "comparison" "qualification")
cp_json_assert_on("${q1_json}" "compatible flag" "comparison" "compatible")
cp_json_assert_eq("${q1_json}" "none" "qualification promotion" "comparison" "promotion")
cp_json_length("${q1_json}" q1_required_len "required_operations")
cp_assert_eq("${q1_required_len}" "8" "qualification required operation count")
cp_json_length("${q1_json}" q1_diff_len "comparison" "differences")
cp_assert_eq("${q1_diff_len}" "0" "compatible candidate has no differences")
foreach(op IN ITEMS startup symbol_resolution inspect_project inspect_sheets inspect_part inspect_net relocation failure_cases)
  cp_json_assert_on("${q1_json}" "current ${op} ok" "current" "operations" ${op} "ok")
  cp_json_assert_on("${q1_json}" "candidate ${op} ok" "candidate" "operations" ${op} "ok")
  string(JSON cur_hash GET "${q1_json}" "current" "operations" ${op} "result_hash")
  string(JSON cand_hash GET "${q1_json}" "candidate" "operations" ${op} "result_hash")
  if(NOT cur_hash STREQUAL cand_hash)
    message(FATAL_ERROR "Compatible candidate operation ${op} differed: ${cur_hash} != ${cand_hash}")
  endif()
endforeach()
# The workspaces are separate and contain only cataloged fixture files.
if(EXISTS "${base}/q1-work/current/project/customer.kicad_sch"
   OR EXISTS "${base}/q1-work/candidate/project/customer.kicad_sch")
  message(FATAL_ERROR "Qualification workspace contains an unregistered project file")
endif()
if(NOT EXISTS "${base}/q1-work/current/project/inspect-mini.kicad_sch"
   OR NOT EXISTS "${base}/q1-work/candidate/relocated/nested/project/inspect-mini.kicad_sch")
  message(FATAL_ERROR "Qualification workspaces did not isolate the fixture copies")
endif()
cp_json_assert_on("${q1_json}" "current workspace unchanged" "current" "workspace_unchanged")
cp_json_assert_on("${q1_json}" "candidate workspace unchanged" "candidate" "workspace_unchanged")

# Wrong library fingerprint: rejected, differences recorded, no promotion.
set(q2_report "${base}/q2-report.json")
cp_run_qualify("wrong-fingerprint" "${CLI}" "${CANDIDATE_ENGINE}" "${cur_cli}" "${cur_share}"
  "${wrong_cli}" "${wrong_share}" "inspect-mini" "${FIXTURES}" "${q2_report}"
  "${base}/q2-work" q2_res)
file(READ "${base}/q2-report.json" q2_json)
cp_json_assert_eq("${q2_json}" "rejected" "wrong fingerprint qualification"
  "comparison" "qualification")
cp_json_assert_off("${q2_json}" "wrong fingerprint compatible" "comparison" "compatible")
cp_json_assert_eq("${q2_json}" "none" "wrong fingerprint promotion" "comparison" "promotion")
cp_json_assert_off("${q2_json}" "wrong fingerprint library match"
  "comparison" "library_fingerprints_match")
cp_json_assert_eq("${q2_json}" "fnv1a64:017782bc0b8fe57c" "wrong candidate current fingerprint"
  "current" "library_fingerprints" "symbols")
if(NOT EXISTS "${base}/q2-work/candidate/project" OR NOT EXISTS "${base}/q2-work/current/project")
  message(FATAL_ERROR "Wrong fingerprint qualification did not use separate workspaces")
endif()
cp_json_length("${q2_json}" q2_reason_count "comparison" "rejection_reasons")
set(q2_has_reason FALSE)
if(q2_reason_count LESS 1)
  message(FATAL_ERROR "Wrong fingerprint report has no rejection reasons")
endif()
math(EXPR q2_last "${q2_reason_count}-1")
foreach(i RANGE 0 ${q2_last})
  string(JSON reason GET "${q2_json}" "comparison" "rejection_reasons" ${i})
  if(reason STREQUAL "library_fingerprint_mismatch")
    set(q2_has_reason TRUE)
  endif()
endforeach()
if(NOT q2_has_reason)
  message(FATAL_ERROR "Wrong fingerprint report did not record library_fingerprint_mismatch")
endif()
cp_json_length("${q2_json}" q2_diff_count "comparison" "differences")
if(q2_diff_count LESS 1)
  message(FATAL_ERROR "Wrong fingerprint report recorded no operation differences")
endif()
cp_run_gate("wrong-fingerprint" "${q2_report}" "${base}/q2-gate.json" FALSE)
if(NOT GATE_RESULT_JSON MATCHES "\"reason\":\"candidate_rejected\"")
  message(FATAL_ERROR "Wrong fingerprint gate reason missing: ${GATE_RESULT_JSON}")
endif()

# Failing prerelease candidate: probe completes, operation results differ and
# qualification rejects it. The current tested CLI still works.
set(q3_report "${base}/q3-report.json")
cp_run_qualify("failing-prerelease" "${CLI}" "${CLI}" "${cur_cli}" "${cur_share}"
  "${pre_cli}" "${pre_share}" "inspect-mini" "${FIXTURES}" "${q3_report}"
  "${base}/q3-work" q3_res)
file(READ "${q3_report}" q3_json)
cp_json_assert_eq("${q3_json}" "rejected" "failing prerelease qualification"
  "comparison" "qualification")
cp_json_assert_off("${q3_json}" "failing prerelease compatible" "comparison" "compatible")
cp_json_assert_eq("${q3_json}" "10.0.10+${candidate}" "failing prerelease exact build"
  "candidate" "build" "exact_build")
cp_json_assert_eq("${q3_json}" "none" "failing prerelease promotion" "comparison" "promotion")
cp_run_gate("failing-prerelease" "${q3_report}" "${base}/q3-gate.json" FALSE)
if(NOT GATE_RESULT_JSON MATCHES "\"reason\":\"candidate_rejected\"")
  message(FATAL_ERROR "Failing prerelease gate reason missing: ${GATE_RESULT_JSON}")
endif()
cp_run("${base}" q3_cur_out q3_cur_err q3_cur_res
  "${CMAKE_COMMAND}" -E env
  "PATH=${empty_dir}" "ProgramFiles=${empty_dir}"
  "KICAD_CLI=${cur_cli}" "KICAD_SHARE=${cur_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${FIXTURES}/inspect-mini" --part R1)
cp_assert_eq("${q3_cur_res}" "0" "current tested CLI still works after prerelease rejection (${q3_cur_err})")
cp_json_assert_on("${q3_cur_out}" "current CLI inspect ok after prerelease rejection" "ok")

# Unknown fixture and a tampered fixture copy are refused before any run.
set(q4_report "${base}/q4-report.json")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DENGINE_CURRENT=${CLI}" "-DENGINE_CANDIDATE=${CANDIDATE_ENGINE}"
    "-DCURRENT_CLI=${cur_cli}" "-DCURRENT_SHARE=${cur_share}"
    "-DCANDIDATE_CLI=${cand_cli}" "-DCANDIDATE_SHARE=${cand_share}"
    "-DFIXTURE_MANIFEST=${SOURCE_DIR}/fixtures/qualification.json"
    "-DFIXTURE_ID=missing-fixture"
    "-DFIXTURE_ROOT=${FIXTURES}"
    "-DWORK_ROOT=${base}/q4-work" "-DOUT_JSON=${q4_report}"
    -P "${SOURCE_DIR}/.github/checks/qualify.cmake"
  RESULT_VARIABLE q4_res OUTPUT_VARIABLE q4_out ERROR_VARIABLE q4_err TIMEOUT 60)
if(q4_res EQUAL 0)
  message(FATAL_ERROR "Unknown qualification fixture was accepted")
endif()

set(tampered_root "${base}/tampered-fixtures")
file(COPY "${FIXTURES}/inspect-mini/" DESTINATION "${tampered_root}/inspect-mini")
file(APPEND "${tampered_root}/inspect-mini/power.kicad_sch" "\n(customer_edit)\n")
file(COPY "${FIXTURES}/qualification.json" DESTINATION "${tampered_root}")
execute_process(
  COMMAND "${CMAKE_COMMAND}"
    "-DENGINE_CURRENT=${CLI}" "-DENGINE_CANDIDATE=${CANDIDATE_ENGINE}"
    "-DCURRENT_CLI=${cur_cli}" "-DCURRENT_SHARE=${cur_share}"
    "-DCANDIDATE_CLI=${cand_cli}" "-DCANDIDATE_SHARE=${cand_share}"
    "-DFIXTURE_MANIFEST=${tampered_root}/qualification.json"
    "-DFIXTURE_ID=inspect-mini"
    "-DFIXTURE_ROOT=${tampered_root}"
    "-DWORK_ROOT=${base}/q5-work" "-DOUT_JSON=${base}/q5-report.json"
    -P "${SOURCE_DIR}/.github/checks/qualify.cmake"
  RESULT_VARIABLE q5_res OUTPUT_VARIABLE q5_out ERROR_VARIABLE q5_err TIMEOUT 60)
if(q5_res EQUAL 0)
  message(FATAL_ERROR "Tampered redistributable fixture was accepted by qualification")
endif()

# Extra files beside the cataloged fixture (for example a customer project)
# are never copied into qualification workspaces or used for results.
set(extra_root "${base}/extra-fixtures")
file(COPY "${FIXTURES}/inspect-mini/" DESTINATION "${extra_root}/inspect-mini")
file(COPY "${FIXTURES}/qualification.json" DESTINATION "${extra_root}")
file(WRITE "${extra_root}/inspect-mini/customer.kicad_sch" "(kicad_sch (version 20260306))\n")
file(SHA256 "${extra_root}/inspect-mini/customer.kicad_sch" customer_before)
set(q6_report "${base}/q6-report.json")
cp_run_qualify("extra-fixture-files" "${CLI}" "${CANDIDATE_ENGINE}" "${cur_cli}" "${cur_share}"
  "${cand_cli}" "${cand_share}" "inspect-mini" "${extra_root}" "${q6_report}"
  "${base}/q6-work" q6_res)
file(READ "${q6_report}" q6_json)
cp_json_assert_eq("${q6_json}" "qualified_for_data_only_proposal" "extra fixture qualification"
  "comparison" "qualification")
if(EXISTS "${base}/q6-work/current/project/customer.kicad_sch"
   OR EXISTS "${base}/q6-work/candidate/project/customer.kicad_sch")
  message(FATAL_ERROR "Uncataloged customer project file was copied into qualification")
endif()
file(SHA256 "${extra_root}/inspect-mini/customer.kicad_sch" customer_after)
cp_assert_eq("${customer_after}" "${customer_before}" "uncataloged project file preservation")
cp_run_gate("extra-fixture-files" "${q6_report}" "${base}/q6-gate.json" TRUE)

# Adapter capability integrity: an unmapped supported operation or unequal
# supported-operation lists must produce a hash-consistent rejected report and
# the gate must reject that report independently.
set(wrap_cur_extra "${base}/wrap-current-extra${EXE_SUFFIX}")
set(wrap_cand_extra "${base}/wrap-candidate-extra${EXE_SUFFIX}")
cp_make_engine_wrapper("${wrap_cur_extra}" "${CLI}" "extra")
cp_make_engine_wrapper("${wrap_cand_extra}" "${CANDIDATE_ENGINE}" "extra")
set(q7_report "${base}/q7-report.json")
cp_run_qualify("unmapped-operation" "${wrap_cur_extra}" "${wrap_cand_extra}"
  "${cur_cli}" "${cur_share}" "${cand_cli}" "${cand_share}" "inspect-mini"
  "${FIXTURES}" "${q7_report}" "${base}/q7-work" q7_res)
file(READ "${q7_report}" q7_json)
cp_json_assert_eq("${q7_json}" "rejected" "unmapped runner qualification"
  "comparison" "qualification")
cp_json_assert_off("${q7_json}" "unmapped runner compatible" "comparison" "compatible")
cp_json_assert_eq("${q7_json}" "none" "unmapped runner promotion"
  "comparison" "promotion")
cp_json_length("${q7_json}" q7_unmapped_count "comparison" "unmapped_supported_operations")
cp_assert_eq("${q7_unmapped_count}" "1" "unmapped operation count")
cp_json_assert_eq("${q7_json}" "future_adapter_operation" "unmapped operation name"
  "comparison" "unmapped_supported_operations" 0)
cp_json_length("${q7_json}" q7_reason_count "comparison" "rejection_reasons")
if(q7_reason_count LESS 1)
  message(FATAL_ERROR "Unmapped operation report has no rejection reasons")
endif()
set(q7_has_unmapped_reason FALSE)
math(EXPR q7_reason_last "${q7_reason_count}-1")
foreach(i RANGE 0 ${q7_reason_last})
  string(JSON reason GET "${q7_json}" "comparison" "rejection_reasons" ${i})
  if(reason STREQUAL "unmapped_supported_operation:future_adapter_operation")
    set(q7_has_unmapped_reason TRUE)
  endif()
endforeach()
if(NOT q7_has_unmapped_reason)
  message(FATAL_ERROR "Unmapped operation report did not record the runner rejection")
endif()
cp_run_gate("unmapped-operation" "${q7_report}" "${base}/q7-gate.json" FALSE)
if(NOT GATE_RESULT_JSON MATCHES "\"reason\":\"candidate_rejected\"")
  message(FATAL_ERROR "Unmapped operation gate reason missing: ${GATE_RESULT_JSON}")
endif()

set(wrap_cand_drop "${base}/wrap-candidate-drop${EXE_SUFFIX}")
cp_make_engine_wrapper("${wrap_cand_drop}" "${CANDIDATE_ENGINE}" "drop_net")
set(q8_report "${base}/q8-report.json")
cp_run_qualify("supported-operation-mismatch" "${CLI}" "${wrap_cand_drop}"
  "${cur_cli}" "${cur_share}" "${cand_cli}" "${cand_share}" "inspect-mini"
  "${FIXTURES}" "${q8_report}" "${base}/q8-work" q8_res)
file(READ "${q8_report}" q8_json)
cp_json_assert_eq("${q8_json}" "rejected" "mismatch runner qualification"
  "comparison" "qualification")
cp_json_assert_off("${q8_json}" "mismatch runner compatible" "comparison" "compatible")
cp_json_assert_eq("${q8_json}" "none" "mismatch runner promotion"
  "comparison" "promotion")
cp_json_length("${q8_json}" q8_unmapped_count "comparison" "unmapped_supported_operations")
cp_assert_eq("${q8_unmapped_count}" "0" "mismatch unmapped operation count")
cp_json_length("${q8_json}" q8_reason_count "comparison" "rejection_reasons")
if(q8_reason_count LESS 1)
  message(FATAL_ERROR "Mismatch report has no rejection reasons")
endif()
set(q8_has_mismatch_reason FALSE)
math(EXPR q8_reason_last "${q8_reason_count}-1")
foreach(i RANGE 0 ${q8_reason_last})
  string(JSON reason GET "${q8_json}" "comparison" "rejection_reasons" ${i})
  if(reason STREQUAL "supported_operation_mismatch")
    set(q8_has_mismatch_reason TRUE)
  endif()
endforeach()
if(NOT q8_has_mismatch_reason)
  message(FATAL_ERROR "Mismatch report did not record supported_operation_mismatch")
endif()
cp_run_gate("supported-operation-mismatch" "${q8_report}" "${base}/q8-gate.json" FALSE)
if(NOT GATE_RESULT_JSON MATCHES "\"reason\":\"candidate_rejected\"")
  message(FATAL_ERROR "Mismatch gate reason missing: ${GATE_RESULT_JSON}")
endif()

# Host-derived profile data for the default engine did not accept the new
# commit, yet the same source built with reviewed data does (K2).
set(k2_cand_check "${candidate_build}/copperline${EXE_SUFFIX}")
if(NOT EXISTS "${k2_cand_check}")
  message(FATAL_ERROR "K2 candidate engine is missing")
endif()
cp_snapshot("${FIXTURES}/inspect-mini" fixtures_after)
cp_assert_unchanged("${fixtures_before}" "${fixtures_after}" "redistributable fixture source")
message(STATUS "PASS installed_qualification")
