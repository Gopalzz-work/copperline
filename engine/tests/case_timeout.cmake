include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/timeout")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/hang" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/hang/bin/stub-hang" "hang\n")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" project_before)
cp_snapshot("${base}/hang" stub_before)

string(TIMESTAMP start "%s")
cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/hang/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/hang/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "${CLI}" inspect "${base}/project" --part R1)
string(TIMESTAMP stop "%s")
math(EXPR elapsed "${stop}-${start}")

cp_expect_error("${res}" "${out}" "6" "timeout" "timeout" "timeout")
if(elapsed GREATER 5)
  message(FATAL_ERROR "Timeout took ${elapsed} seconds; child was not bounded")
endif()
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")
cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}" "timeout project preservation")
cp_snapshot("${base}/hang" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "timeout library preservation")

cp_prepare_project("${base}/recorded")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/recorded/copperline-toolchain.json" ONLY_IF_DIFFERENT)
file(READ "${base}/recorded/copperline-toolchain.json" prof)
string(REPLACE "\"10.0.8\"" "\"10.0.9\"" prof "${prof}")
string(REPLACE "\"e432beac2668303194ba2040274f9e5efe773fc0\""
  "\"2222222222222222222222222222222222222222\"" prof "${prof}")
file(WRITE "${base}/recorded/copperline-toolchain.json" "${prof}")
cp_snapshot("${base}/recorded" recorded_before)
cp_run("${base}/cwd" out2 err2 res2
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/hang/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "${CLI}" inspect "${base}/recorded" --part R1)
cp_expect_error("${res2}" "${out2}" "6" "timeout" "timeout" "recorded timeout")
cp_json_assert_type("${out2}" "NULL" "recorded timeout selected null"
  "toolchain" "selected")
cp_snapshot("${base}/recorded" recorded_after)
cp_assert_unchanged("${recorded_before}" "${recorded_after}" "recorded timeout preservation")
message(STATUS "PASS installed_timeout")
