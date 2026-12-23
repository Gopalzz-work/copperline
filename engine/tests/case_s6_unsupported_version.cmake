cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
# This case tests discovery, so a KiCad of the host stays a candidate.
cp_show_host_kicad()

set(base "${WORK}/s6-unsupported-version")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.10" "1111111111111111111111111111111111111111")
cp_install_stub("${base}/unverified" "10.0.8"
  "2222222222222222222222222222222222222222")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)
cp_snapshot("${base}/stub" stub_before)
cp_snapshot("${base}/unverified" unverified_before)

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project" --part R1)
cp_expect_error("${res}" "${out}" "7" "environment" "unsupported_version"
  "unsupported cli version")
cp_json_find_cli(stub_idx "${out}" "/stub/bin/kicad-cli")
if(stub_idx LESS 0)
  message(FATAL_ERROR "Expected the unsupported stub candidate in available list")
endif()
cp_json_assert_eq("${out}" "10.0.10" "detected version"
  "toolchain" "available" ${stub_idx} "version")
cp_json_assert_eq("${out}" "unsupported" "compatibility"
  "toolchain" "available" ${stub_idx} "compatibility")
cp_json_assert_off("${out}" "supported false"
  "toolchain" "available" ${stub_idx} "supported")
cp_json_assert_off("${out}" "libraries not checked"
  "toolchain" "available" ${stub_idx} "libraries_checked")
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")

cp_run_stub("${base}/unverified" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/project" --part R1)
cp_expect_error("${res2}" "${out2}" "7" "environment" "unsupported_version"
  "unverified build explicit")
cp_json_find_cli(unverified_idx "${out2}" "/unverified/bin/kicad-cli")
if(unverified_idx LESS 0)
  message(FATAL_ERROR "Expected unverified candidate in available list")
endif()
cp_json_assert_eq("${out2}" "10.0.8" "unverified version"
  "toolchain" "available" ${unverified_idx} "version")
cp_json_assert_eq("${out2}" "unverified_build" "unverified compatibility"
  "toolchain" "available" ${unverified_idx} "compatibility")
cp_json_assert_off("${out2}" "unverified not supported"
  "toolchain" "available" ${unverified_idx} "supported")
cp_json_assert_type("${out2}" "NULL" "unverified selected null"
  "toolchain" "selected")

cp_run("${base}/cwd" out3 err3 res3
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/unverified/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
# Automatic selection must never pick the unverified build. If the host has a
# supported installation, it may select that installation; otherwise it must
# report unsupported_version.
if("${res3}" STREQUAL "0")
  cp_json_assert_on("${out3}" "supported automatic selection ok" "ok")
  cp_json_assert_on("${out3}" "automatic selection chooses supported"
    "toolchain" "selected" "supported")
  cp_json_assert_eq("${out3}" "supported" "automatic selection compatibility"
    "toolchain" "selected" "compatibility")
  string(JSON selected_cli ERROR_VARIABLE selected_error GET "${out3}"
    "toolchain" "selected" "cli")
  if(selected_error STREQUAL "" OR selected_error STREQUAL "NOTFOUND")
    if(selected_cli MATCHES "/unverified/bin/kicad-cli")
      message(FATAL_ERROR "Automatic selection chose the unverified build: ${selected_cli}")
    endif()
  else()
    message(FATAL_ERROR "Automatic selection result has no selected cli: ${selected_error}")
  endif()
else()
  cp_assert_eq("${res3}" "7" "unverified automatic environment exit (${err3})")
  string(JSON auto_reason ERROR_VARIABLE auto_reason_err GET "${out3}"
    "error" "reason")
  if(NOT auto_reason_err STREQUAL "" AND NOT auto_reason_err STREQUAL "NOTFOUND")
    message(FATAL_ERROR "Automatic discovery error has no reason: ${auto_reason_err}")
  endif()
  set(valid_auto_reasons unsupported_version ambiguous_toolchain missing_library
    unreadable_library empty_library library_format library_sample library_limit)
  list(FIND valid_auto_reasons "${auto_reason}" auto_reason_index)
  if(auto_reason_index EQUAL -1)
    message(FATAL_ERROR "Unexpected automatic discovery error reason: ${auto_reason}")
  endif()
  cp_expect_error("${res3}" "${out3}" "7" "environment" "${auto_reason}"
    "unverified build automatic")
  cp_json_assert_type("${out3}" "NULL" "unverified automatic selected null"
    "toolchain" "selected")
endif()
cp_json_find_cli(unverified_auto_idx "${out3}" "/unverified/bin/kicad-cli")
if(unverified_auto_idx LESS 0)
  message(FATAL_ERROR "Expected unverified candidate in automatic available list")
endif()
cp_json_assert_eq("${out3}" "unverified_build" "automatic unverified compatibility"
  "toolchain" "available" ${unverified_auto_idx} "compatibility")
cp_json_assert_off("${out3}" "automatic unverified not supported"
  "toolchain" "available" ${unverified_auto_idx} "supported")
cp_json_assert_off("${out3}" "automatic unverified not selected"
  "toolchain" "available" ${unverified_auto_idx} "selected")

# Two compatible installations outrank an unsupported candidate.
cp_prepare_project("${base}/compat-project")
cp_install_stub("${base}/compat-a" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/compat-b" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
set(compat_path "${base}/compat-a/bin${CP_PATH_SEP}${base}/compat-b/bin")
string(REPLACE ";" "\\;" compat_env "PATH=${compat_path}")
cp_run("${base}/cwd" out_compat err_compat res_compat
  "${CMAKE_COMMAND}" -E env
  "${compat_env}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE=${base}/compat-a/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/compat-project" --part R1)
cp_expect_error("${res_compat}" "${out_compat}" "7" "environment"
  "ambiguous_toolchain" "two compatible installations")
cp_json_assert_type("${out_compat}" "NULL" "compatible ambiguous selected null"
  "toolchain" "selected")
foreach(compat_label a b)
  cp_json_find_cli(compat_idx "${out_compat}" "/compat-${compat_label}/bin/kicad-cli")
  if(compat_idx LESS 0)
    message(FATAL_ERROR "Expected compat-${compat_label} in available list")
  endif()
  cp_json_assert_on("${out_compat}" "compat-${compat_label} supported"
    "toolchain" "available" ${compat_idx} "supported")
  cp_json_assert_off("${out_compat}" "compat-${compat_label} not selected"
    "toolchain" "available" ${compat_idx} "selected")
endforeach()

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "unsupported version preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "unsupported library preservation")
cp_snapshot("${base}/unverified" unverified_after)
cp_assert_unchanged("${unverified_before}" "${unverified_after}"
  "unverified library preservation")
message(STATUS "PASS installed_s6_unsupported_version")
