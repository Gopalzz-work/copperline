cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/s6-missing-cli")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)

cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/missing-bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_expect_error("${res}" "${out}" "7" "environment" "missing_cli" "missing cli")
cp_json_assert_type("${out}" "NULL" "selected toolchain" "toolchain" "selected")
cp_json_assert_type("${out}" "NULL" "recorded profile" "toolchain" "recorded")

# Regression property (BUG-3): a compatible host installation on PATH is
# discoverable and probed, yet explicit missing KICAD_CLI fails deterministically
# with missing_cli, selects nothing and leaves the project and libraries intact.
cp_install_stub("${base}/host-stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_snapshot("${base}/host-stub" host_before)
cp_run("${base}/cwd" host_missing_out host_missing_err host_missing_res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/host-stub/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/missing-bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/host-stub/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_expect_error("${host_missing_res}" "${host_missing_out}" "7" "environment"
  "missing_cli" "host-installed missing-cli guard")
cp_json_assert_type("${host_missing_out}" "NULL"
  "host-installed missing selected" "toolchain" "selected")
cp_json_assert_type("${host_missing_out}" "NULL"
  "host-installed missing recorded" "toolchain" "recorded")
cp_json_find_cli(host_idx "${host_missing_out}" "host-stub")
if(host_idx LESS 0)
  message(FATAL_ERROR
    "Host-installed stub was not discoverable in the toolchain evidence")
endif()
cp_json_assert_on("${host_missing_out}" "host-installed stub supported"
  "toolchain" "available" ${host_idx} "supported")
cp_json_assert_eq("${host_missing_out}" "supported"
  "host-installed stub compatibility" "toolchain" "available" ${host_idx}
  "compatibility")
cp_json_assert_off("${host_missing_out}" "host-installed stub not selected"
  "toolchain" "available" ${host_idx} "selected")
cp_snapshot("${base}/host-stub" host_after)
cp_assert_unchanged("${host_before}" "${host_after}" "host stub preservation")
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "missing cli preservation")
message(STATUS "PASS installed_s6_missing_cli")
