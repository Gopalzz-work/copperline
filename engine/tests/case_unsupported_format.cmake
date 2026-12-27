cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/unsupported-format")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
file(READ "${base}/project/inspect-mini.kicad_sch" content)
string(REPLACE "(version 20260306)" "(version 20990101)" content "${content}")
file(WRITE "${base}/project/inspect-mini.kicad_sch" "${content}")
cp_snapshot("${base}/project" before)

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project")
cp_expect_error("${res}" "${out}" "4" "unsupported_format" "unsupported_format"
  "unsupported format")
cp_json_assert_eq("${out}" "10.0.8" "toolchain still reported"
  "toolchain" "selected" "version")
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "unsupported format preservation")
cp_json_assert_match("${out}" "newer KiCad saved.*copperline upgrade <project>"
  "newer format" "error" "recovery")
# The command explains only newer files.
string(REPLACE "(version 20990101)" "(version 20200101)" content "${content}")
file(WRITE "${base}/project/inspect-mini.kicad_sch" "${content}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  inspect "${base}/project")
cp_expect_error("${res}" "${out}" "4" "unsupported_format" "unsupported_format"
  "older format")
cp_json_assert_match("${out}" "^Open the project with a qualified" "older format"
  "error" "recovery")
message(STATUS "PASS installed_unsupported_format")
