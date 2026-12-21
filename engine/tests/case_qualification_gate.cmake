# Exercise the qualification gate on synthetic copperline.qualification.v1
# reports. Prove positive acceptance, missing required results, stale hashes,
# wrong fingerprints, rejected candidates and manifest mismatches.
cmake_policy(SET CMP0054 NEW)
foreach(required GATE_SCRIPT SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
if(NOT EXISTS "${GATE_SCRIPT}")
  message(FATAL_ERROR "Qualification gate script is missing: ${GATE_SCRIPT}")
endif()
include("${SOURCE_DIR}/.github/checks/qualification-canonical.cmake")

set(base "${WORK}/qualification-gate")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

set(ops startup symbol_resolution inspect_project inspect_sheets inspect_part inspect_net relocation failure_cases)
set(manifest_sha "1111111111111111111111111111111111111111111111111111111111111111")
set(other_sha "2222222222222222222222222222222222222222222222222222222222222222")
set(installer_cur "3333333333333333333333333333333333333333333333333333333333333333")
set(installer_cand "4444444444444444444444444444444444444444444444444444444444444444")

# Build a report. Lists carry supported_operations for current and candidate;
# report_unmapped lists the recorded comparison.unmapped_supported_operations.
# include_unmapped=FALSE omits the recorded unmapped evidence field.
function(cp_supported_json supported_list out_var)
  set(entries "")
  foreach(op IN LISTS supported_list)
    if(entries STREQUAL "")
      set(entries "\"${op}\"")
    else()
      set(entries "${entries},\"${op}\"")
    endif()
  endforeach()
  if(entries STREQUAL "")
    set(${out_var} "[]" PARENT_SCOPE)
  else()
    set(${out_var} "[${entries}]" PARENT_SCOPE)
  endif()
endfunction()

function(cp_make_report_ext out_path compatible omit_op mismatch_op wrong_fp
         rejected promotion installer_candidate cur_supported cand_supported
         report_unmapped include_unmapped)
  set(commit_cur "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")
  set(commit_cand "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")
  set(sym_cur "fnv1a64:017782bc0b8fe57c")
  set(fp_cur "fnv1a64:ac4e8c6b11d70a54")
  set(sym_cand "${sym_cur}")
  set(fp_cand "${fp_cur}")
  if(wrong_fp)
    set(sym_cand "fnv1a64:0000000000000000")
  endif()
  set(ops_cur "")
  set(ops_cand "")
  set(canon_cur "")
  set(canon_cand "")
  foreach(op IN LISTS ops)
    string(SHA256 h_cur "op-${op}")
    set(h_cand "${h_cur}")
    if(op STREQUAL mismatch_op)
      set(h_cand "5555555555555555555555555555555555555555555555555555555555555555")
    endif()
    set(obj_cur "{\"ok\":true,\"exit_code\":0,\"result_hash\":\"${h_cur}\",\"details\":{}}")
    set(obj_cand "{\"ok\":true,\"exit_code\":0,\"result_hash\":\"${h_cand}\",\"details\":{}}")
    if(ops_cur STREQUAL "")
      set(ops_cur "\"${op}\":${obj_cur}")
      set(canon_cur "${op}:1:0:${h_cur}")
    else()
      set(ops_cur "${ops_cur},\"${op}\":${obj_cur}")
      set(canon_cur "${canon_cur};${op}:1:0:${h_cur}")
    endif()
    if(NOT op STREQUAL omit_op)
      if(ops_cand STREQUAL "")
        set(ops_cand "\"${op}\":${obj_cand}")
        set(canon_cand "${op}:1:0:${h_cand}")
      else()
        set(ops_cand "${ops_cand},\"${op}\":${obj_cand}")
        set(canon_cand "${canon_cand};${op}:1:0:${h_cand}")
      endif()
    endif()
  endforeach()
  cp_supported_json("${cur_supported}" supported_json_cur)
  cp_supported_json("${cand_supported}" supported_json_cand)
  cp_qual_workspace_text(ws_text_cur "current" "10.0.8" "${commit_cur}"
    "10.0.8+${commit_cur}" "${installer_cur}" "${sym_cur}" "${fp_cur}"
    "${cur_supported}" "1" "1" "1" "${canon_cur}")
  string(SHA256 ws_hash_cur "${ws_text_cur}")
  cp_qual_workspace_text(ws_text_cand "candidate" "10.0.8" "${commit_cand}"
    "10.0.8+${commit_cand}" "${installer_candidate}" "${sym_cand}" "${fp_cand}"
    "${cand_supported}" "1" "1" "1" "${canon_cand}")
  string(SHA256 ws_hash_cand "${ws_text_cand}")
  set(ws_cur "{\"label\":\"current\",\"platform\":\"Linux/x86_64\",\"engine_version\":\"copperline 0.1.0\",\"build\":{\"probe_ok\":true,\"version\":\"10.0.8\",\"commit\":\"${commit_cur}\",\"exact_build\":\"10.0.8+${commit_cur}\"},\"installer_sha256\":\"${installer_cur}\",\"installer_sha256_source\":\"executable\",\"library_fingerprints\":{\"symbols\":\"${sym_cur}\",\"footprints\":\"${fp_cur}\"},\"supported_operations\":${supported_json_cur},\"engine_build_matches_probe\":true,\"relocation_matches_part\":true,\"workspace_unchanged\":true,\"operations\":{${ops_cur}},\"result_hash\":\"${ws_hash_cur}\"}")
  set(ws_cand "{\"label\":\"candidate\",\"platform\":\"Linux/x86_64\",\"engine_version\":\"copperline 0.1.0\",\"build\":{\"probe_ok\":true,\"version\":\"10.0.8\",\"commit\":\"${commit_cand}\",\"exact_build\":\"10.0.8+${commit_cand}\"},\"installer_sha256\":\"${installer_candidate}\",\"installer_sha256_source\":\"executable\",\"library_fingerprints\":{\"symbols\":\"${sym_cand}\",\"footprints\":\"${fp_cand}\"},\"supported_operations\":${supported_json_cand},\"engine_build_matches_probe\":true,\"relocation_matches_part\":true,\"workspace_unchanged\":true,\"operations\":{${ops_cand}},\"result_hash\":\"${ws_hash_cand}\"}")

  set(required_json "[\"startup\",\"symbol_resolution\",\"inspect_project\",\"inspect_sheets\",\"inspect_part\",\"inspect_net\",\"relocation\",\"failure_cases\"]")
  if(rejected)
    set(compat_json "false")
    set(qual_text "rejected")
    set(eligible_json "false")
    set(reasons_json "[\"library_fingerprint_mismatch\"]")
  else()
    set(compat_json "true")
    set(qual_text "qualified_for_data_only_proposal")
    set(eligible_json "true")
    set(reasons_json "[]")
  endif()
  cp_qual_bool_bit(compat_bit "${compat_json}")
  # cp_qual_bool_bit expects TRUE/ON style; derive bit explicitly.
  if(compatible)
    set(compat_bit "1")
  else()
    set(compat_bit "0")
  endif()
  cp_qual_report_text(report_text "${manifest_sha}" "inspect-mini" "${ops}"
    "${ws_hash_cur}" "${ws_hash_cand}" "${compat_bit}")
  string(SHA256 report_hash "${report_text}")
  if(include_unmapped)
    cp_supported_json("${report_unmapped}" unmapped_json)
    set(unmapped_field "\"unmapped_supported_operations\":${unmapped_json},")
  else()
    set(unmapped_field "")
  endif()
  set(report "{\"schema\":\"copperline.qualification.v1\",\"fixture\":{\"id\":\"inspect-mini\",\"manifest_sha256\":\"${manifest_sha}\",\"files\":{\"inspect-mini.kicad_pro\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}},\"required_operations\":${required_json},\"current\":${ws_cur},\"candidate\":${ws_cand},\"comparison\":{\"differences\":[],\"matching_operations\":[],\"build_changes\":{\"version_changed\":false,\"commit_changed\":true,\"exact_build_changed\":true},\"library_fingerprints_match\":true,${unmapped_field}\"compatible\":${compat_json},\"qualification\":\"${qual_text}\",\"eligible_for_data_only_proposal\":${eligible_json},\"promotion\":\"${promotion}\",\"rejection_reasons\":${reasons_json},\"pending_capability_operations\":[]},\"report_hash\":\"${report_hash}\"}\n")
  file(WRITE "${out_path}" "${report}")
endfunction()

function(cp_make_report out_path compatible omit_op mismatch_op wrong_fp
         rejected promotion installer_candidate)
  cp_make_report_ext("${out_path}" "${compatible}" "${omit_op}" "${mismatch_op}"
    "${wrong_fp}" "${rejected}" "${promotion}" "${installer_candidate}"
    "inspect_project;inspect_sheets;inspect_part;inspect_net"
    "inspect_project;inspect_sheets;inspect_part;inspect_net" "" TRUE)
endfunction()

set(proof_cases "")
set(proof_ok TRUE)
function(cp_check_gate name report_path expected_ok expected_reason expected_manifest expected_id)
  set(result_path "${base}/${name}.result.json")
  file(REMOVE "${result_path}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}"
      "-DREPORT=${report_path}"
      "-DRESULT=${result_path}"
      "-DEXPECTED_FIXTURE_MANIFEST_SHA256=${expected_manifest}"
      "-DEXPECTED_FIXTURE_ID=${expected_id}"
      -P "${GATE_SCRIPT}"
    RESULT_VARIABLE gate_exit
    OUTPUT_VARIABLE gate_out
    ERROR_VARIABLE gate_err
    TIMEOUT 30)
  set(ok "false")
  set(reason "")
  if(EXISTS "${result_path}")
    file(READ "${result_path}" result_json)
    string(JSON read_ok ERROR_VARIABLE read_err GET "${result_json}" "ok")
    if(read_err STREQUAL "" OR read_err STREQUAL "NOTFOUND")
      set(ok "${read_ok}")
    endif()
    string(JSON read_reason ERROR_VARIABLE reason_err GET "${result_json}" "reason")
    if(reason_err STREQUAL "" OR reason_err STREQUAL "NOTFOUND")
      set(reason "${read_reason}")
    endif()
  endif()
  set(passed FALSE)
  if(expected_ok AND gate_exit EQUAL 0 AND ok STREQUAL "ON")
    set(passed TRUE)
  elseif(NOT expected_ok AND NOT gate_exit EQUAL 0 AND reason STREQUAL expected_reason)
    set(passed TRUE)
  endif()
  if(NOT passed)
    set(proof_ok FALSE PARENT_SCOPE)
    message(STATUS "FAIL qualification gate proof ${name}: exit=${gate_exit} ok=${ok} reason=${reason}")
  else()
    message(STATUS "PASS qualification gate proof ${name}: exit=${gate_exit} reason=${reason}")
  endif()
  set(entry "{\"name\":\"${name}\",\"exit\":${gate_exit},\"reason\":\"${reason}\",\"passed\":${passed}}")
  if(proof_cases STREQUAL "")
    set(proof_cases "${entry}" PARENT_SCOPE)
  else()
    set(proof_cases "${proof_cases},${entry}" PARENT_SCOPE)
  endif()
endfunction()

# Positive: compatible patch with all required operation results.
cp_make_report("${base}/positive.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}")
cp_check_gate("positive" "${base}/positive.json" TRUE "" "${manifest_sha}" "inspect-mini")

# Missing required operation result.
cp_make_report("${base}/missing.json" TRUE inspect_net "" FALSE FALSE "none" "${installer_cand}")
cp_check_gate("missing_required_result" "${base}/missing.json" FALSE "missing_required_result" "${manifest_sha}" "inspect-mini")

# A successful startup/version probe alone is not enough.
set(probe_only "${base}/probe-only.json")
file(WRITE "${probe_only}" "{\"schema\":\"copperline.qualification.v1\",\"fixture\":{\"id\":\"inspect-mini\",\"manifest_sha256\":\"${manifest_sha}\",\"files\":{\"a\":\"b\"}},\"required_operations\":[\"startup\"],\"current\":{},\"candidate\":{},\"comparison\":{\"compatible\":true,\"qualification\":\"qualified_for_data_only_proposal\",\"eligible_for_data_only_proposal\":true,\"promotion\":\"none\",\"rejection_reasons\":[]},\"report_hash\":\"${manifest_sha}\"}\n")
cp_check_gate("version_probe_only" "${probe_only}" FALSE "missing_required_result" "${manifest_sha}" "inspect-mini")

# Stale report hash.
cp_make_report("${base}/stale-report.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}")
file(READ "${base}/stale-report.json" stale_report)
string(REGEX REPLACE "\"report_hash\":\"[0-9a-f]+\"" "\"report_hash\":\"0000000000000000000000000000000000000000000000000000000000000000\"" stale_report "${stale_report}")
file(WRITE "${base}/stale-report.json" "${stale_report}")
cp_check_gate("stale_report_hash" "${base}/stale-report.json" FALSE "invalid_report_hash" "${manifest_sha}" "inspect-mini")

# Stale workspace hash.
cp_make_report("${base}/stale-ws.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}")
file(READ "${base}/stale-ws.json" stale_ws)
string(REGEX REPLACE "\"result_hash\":\"[0-9a-f]+\"" "\"result_hash\":\"0000000000000000000000000000000000000000000000000000000000000000\"" stale_ws "${stale_ws}")
file(WRITE "${base}/stale-ws.json" "${stale_ws}")
cp_check_gate("stale_workspace_hash" "${base}/stale-ws.json" FALSE "invalid_report_hash" "${manifest_sha}" "inspect-mini")

# Wrong fingerprint must reject the candidate.
cp_make_report("${base}/wrong-fp.json" FALSE "" "" TRUE TRUE "none" "${installer_cand}")
cp_check_gate("candidate_rejected" "${base}/wrong-fp.json" FALSE "candidate_rejected" "${manifest_sha}" "inspect-mini")

# Wrong fingerprint claimed compatible must not pass.
cp_make_report("${base}/wrong-fp-claim.json" TRUE "" "" TRUE FALSE "none" "${installer_cand}")
cp_check_gate("wrong_fingerprint_claim" "${base}/wrong-fp-claim.json" FALSE "invalid_report" "${manifest_sha}" "inspect-mini")

# A mismatched operation hash claimed compatible must not pass.
cp_make_report("${base}/mismatch-op.json" TRUE "" inspect_part FALSE FALSE "none" "${installer_cand}")
cp_check_gate("operation_mismatch_claim" "${base}/mismatch-op.json" FALSE "invalid_report" "${manifest_sha}" "inspect-mini")

# Supported operation integrity: hash-consistent reports that claim
# compatibility with an unmapped operation or unequal supported lists fail.
set(verified_ops "inspect_project;inspect_sheets;inspect_part;inspect_net")
set(extra_ops "inspect_project;inspect_sheets;inspect_part;inspect_net;future_adapter_operation")
set(short_ops "inspect_project;inspect_sheets;inspect_part")
cp_make_report_ext("${base}/unmapped-compatible.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}" "${verified_ops}" "${extra_ops}" "" TRUE)
cp_check_gate("unmapped_operation_compatible" "${base}/unmapped-compatible.json" FALSE "unmapped_supported_operation" "${manifest_sha}" "inspect-mini")
cp_make_report_ext("${base}/unmapped-equal.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}" "${extra_ops}" "${extra_ops}" "future_adapter_operation" TRUE)
cp_check_gate("unmapped_operation_equal_lists" "${base}/unmapped-equal.json" FALSE "unmapped_supported_operation" "${manifest_sha}" "inspect-mini")
cp_make_report_ext("${base}/supported-mismatch.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}" "${verified_ops}" "${short_ops}" "" TRUE)
cp_check_gate("supported_operation_mismatch" "${base}/supported-mismatch.json" FALSE "supported_operation_mismatch" "${manifest_sha}" "inspect-mini")
cp_make_report_ext("${base}/missing-unmapped.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}" "${verified_ops}" "${verified_ops}" "" FALSE)
cp_check_gate("missing_unmapped_evidence" "${base}/missing-unmapped.json" FALSE "invalid_report" "${manifest_sha}" "inspect-mini")

# Automatic promotion is never allowed.
cp_make_report("${base}/promotion.json" TRUE "" "" FALSE FALSE "automatic" "${installer_cand}")
cp_check_gate("promotion_not_none" "${base}/promotion.json" FALSE "invalid_report" "${manifest_sha}" "inspect-mini")

# Missing installer hash.
cp_make_report("${base}/no-installer.json" TRUE "" "" FALSE FALSE "none" "")
cp_check_gate("missing_installer" "${base}/no-installer.json" FALSE "invalid_report" "${manifest_sha}" "inspect-mini")

# Manifest mismatch.
cp_make_report("${base}/manifest.json" TRUE "" "" FALSE FALSE "none" "${installer_cand}")
cp_check_gate("manifest_mismatch" "${base}/manifest.json" FALSE "manifest_mismatch" "${other_sha}" "inspect-mini")

# Absent and empty report.
cp_check_gate("missing_report" "${base}/absent.json" FALSE "missing_report" "${manifest_sha}" "inspect-mini")
file(WRITE "${base}/empty.json" "")
cp_check_gate("empty_report" "${base}/empty.json" FALSE "empty_report" "${manifest_sha}" "inspect-mini")

if(NOT proof_ok)
  message(FATAL_ERROR "Qualification gate failure proofs failed; see ${base}")
endif()
file(WRITE "${base}/proofs.json" "{\"ok\":true,\"cases\":[${proof_cases}]}\n")
message(STATUS "PASS unit_qualification_gate: ${base}/proofs.json")
