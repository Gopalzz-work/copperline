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
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "missing cli preservation")
message(STATUS "PASS installed_s6_missing_cli")
