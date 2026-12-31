cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/external-tool-failure")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/fail" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/fail/bin/stub-fail" "fail\n")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" project_before)
cp_snapshot("${base}/fail" stub_before)

cp_run_stub("${base}/fail" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project" --part R1)
cp_expect_error("${res}" "${out}" "5" "external_tool_failure" "probe_failed"
  "external tool failure")
cp_json_find_cli(idx "${out}" "/fail/bin/kicad-cli")
if(idx LESS 0)
  message(FATAL_ERROR "Expected the failing stub candidate in available list")
endif()
cp_json_assert_on("${out}" "probe failed flag"
  "toolchain" "available" ${idx} "probe_failed")
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")
cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}" "tool failure preservation")
cp_snapshot("${base}/fail" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "tool failure library preservation")
message(STATUS "PASS installed_external_tool_failure")
