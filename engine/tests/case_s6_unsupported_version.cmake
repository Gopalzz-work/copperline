include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/s6-unsupported-version")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.9" "1111111111111111111111111111111111111111")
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
cp_json_assert_eq("${out}" "10.0.9" "detected version"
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
  cp_expect_error("${res3}" "${out3}" "7" "environment"
    "unsupported_version" "unverified build automatic")
  cp_json_assert_type("${out3}" "NULL" "unverified automatic selected null"
    "toolchain" "selected")
endif()

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "unsupported version preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "unsupported library preservation")
cp_snapshot("${base}/unverified" unverified_after)
cp_assert_unchanged("${unverified_before}" "${unverified_after}"
  "unverified library preservation")
message(STATUS "PASS installed_s6_unsupported_version")
