cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/input-preservation")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/stub-ok" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/unsupported" "10.0.10" "1111111111111111111111111111111111111111")
cp_install_stub("${base}/hang" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/hang/bin/stub-hang" "hang\n")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" project_before)

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out1 err1 res1
  inspect "${base}/project" --part R1)
cp_assert_eq("${res1}" "0" "success run")
cp_snapshot("${base}/project" after1)
cp_assert_unchanged("${project_before}" "${after1}" "success preservation")

cp_run("${base}/cwd" out2 err2 res2
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/missing-bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project")
cp_expect_error("${res2}" "${out2}" "7" "environment" "missing_cli" "missing cli")
cp_snapshot("${base}/project" after2)
cp_assert_unchanged("${project_before}" "${after2}" "missing cli preservation")

file(REMOVE_RECURSE "${base}/stub/share/kicad/symbols")
cp_snapshot("${base}/stub" library_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out3 err3 res3
  inspect "${base}/project")
cp_expect_error("${res3}" "${out3}" "7" "environment" "missing_library" "missing symbols")
cp_snapshot("${base}/project" after3)
cp_assert_unchanged("${project_before}" "${after3}" "missing library project preservation")
cp_snapshot("${base}/stub" library_after)
cp_assert_unchanged("${library_before}" "${library_after}" "missing library preservation")

cp_run_stub("${base}/unsupported" "${base}/empty" "${base}/cwd" out4 err4 res4
  inspect "${base}/project")
cp_expect_error("${res4}" "${out4}" "7" "environment" "unsupported_version" "unsupported version")
cp_snapshot("${base}/project" after4)
cp_assert_unchanged("${project_before}" "${after4}" "unsupported version preservation")

cp_prepare_project("${base}/bad")
file(WRITE "${base}/bad/inspect-mini.kicad_pro" "{ bad json\n")
cp_snapshot("${base}/bad" bad_before)
cp_run_stub("${base}/stub-ok" "${base}/empty" "${base}/cwd" out5 err5 res5
  inspect "${base}/bad")
cp_expect_error("${res5}" "${out5}" "2" "invalid_input" "malformed_project" "malformed project")
cp_snapshot("${base}/bad" bad_after)
cp_assert_unchanged("${bad_before}" "${bad_after}" "malformed input preservation")

cp_snapshot("${base}/hang" hang_before)
cp_run("${base}/cwd" out6 err6 res6
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/hang/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/hang/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "${CLI}" inspect "${base}/project")
cp_expect_error("${res6}" "${out6}" "6" "timeout" "timeout" "timeout preservation")
cp_snapshot("${base}/project" after6)
cp_assert_unchanged("${project_before}" "${after6}" "timeout project preservation")
cp_snapshot("${base}/hang" hang_after)
cp_assert_unchanged("${hang_before}" "${hang_after}" "timeout library preservation")

message(STATUS "PASS installed_input_preservation")
