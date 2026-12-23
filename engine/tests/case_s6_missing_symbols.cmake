cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/s6-missing-symbols")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
file(REMOVE_RECURSE "${base}/stub/share/kicad/symbols")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)
cp_snapshot("${base}/stub" stub_before)

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project" --part R1)
cp_expect_error("${res}" "${out}" "7" "environment" "missing_library"
  "missing symbols")
# The libraries must be those of this installation, not of the newest release.
cp_json_assert_match("${out}" "official KiCad 10\\.0\\.8 symbol"
  "missing symbols recovery" "error" "recovery")
cp_json_find_cli(stub_idx "${out}" "/stub/bin/kicad-cli")
if(stub_idx LESS 0)
  message(FATAL_ERROR "Expected the stub candidate in available list")
endif()
cp_json_assert_on("${out}" "libraries checked"
  "toolchain" "available" ${stub_idx} "libraries_checked")
cp_json_assert_eq("${out}" "missing" "symbols status"
  "toolchain" "available" ${stub_idx} "libraries" "symbols" "status")
cp_json_assert_eq("${out}" "ok" "footprints status"
  "toolchain" "available" ${stub_idx} "libraries" "footprints" "status")
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "missing symbols preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "missing symbols library preservation")
message(STATUS "PASS installed_s6_missing_symbols")
