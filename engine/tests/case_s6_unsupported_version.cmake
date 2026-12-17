include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/s6-unsupported-version")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.9" "1111111111111111111111111111111111111111")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)
cp_snapshot("${base}/stub" stub_before)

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
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "unsupported version preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "unsupported library preservation")
message(STATUS "PASS installed_s6_unsupported_version")
