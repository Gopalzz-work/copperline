cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/settings")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_stub_cli(stub_cli "${base}/stub")
cp_stub_share(stub_share "${base}/stub")
cp_snapshot("${base}/project" project_before)

function(cp_run_settings out_var err_var res_var)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env ${ARGN}
    "${CLI}" inspect "${base}/project" --part R1
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE res OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${res}" PARENT_SCOPE)
endfunction()

# Relative trusted setting paths are invalid settings.
cp_run_settings(out1 err1 res1
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=stub/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${stub_share}" "COPPERLINE_KICAD_TIMEOUT_MS=")
cp_expect_error("${res1}" "${out1}" "7" "environment" "invalid_setting"
  "relative KICAD_CLI")

cp_run_settings(out2 err2 res2
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=")
cp_expect_error("${res2}" "${out2}" "7" "environment" "invalid_setting"
  "relative KICAD_SHARE")

# Invalid and out-of-range timeouts are invalid settings.
cp_run_settings(out3 err3 res3
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=abc")
cp_expect_error("${res3}" "${out3}" "7" "environment" "invalid_setting"
  "non-numeric timeout")

cp_run_settings(out4 err4 res4
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=99")
cp_expect_error("${res4}" "${out4}" "7" "environment" "invalid_setting"
  "too-small timeout")

cp_run_settings(out5 err5 res5
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=60001")
cp_expect_error("${res5}" "${out5}" "7" "environment" "invalid_setting"
  "too-large timeout")

# Minimum permitted timeout is accepted even when no executable resolves.
# The missing KICAD_CLI keeps this assertion independent of host process startup
# time while still proving the boundary value is reported.
cp_run_settings(out6 err6 res6
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/missing-bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=100")
cp_expect_error("${res6}" "${out6}" "7" "environment" "missing_cli"
  "minimum timeout accepted")
cp_json_assert_eq("${out6}" "100" "minimum timeout reported"
  "toolchain" "timeout_ms")

# Overlong environment values stop with limit_exceeded instead of becoming unset.
string(REPEAT "A" 8200 long_value)
cp_run_settings(out7 err7 res7
  "PATH=${base}/stub/bin" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${long_value}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=")
cp_expect_error("${res7}" "${out7}" "2" "invalid_input" "limit_exceeded"
  "overlong KICAD_CLI")

cp_run_settings(out8 err8 res8
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${long_value}"
  "COPPERLINE_KICAD_TIMEOUT_MS=")
cp_expect_error("${res8}" "${out8}" "2" "invalid_input" "limit_exceeded"
  "overlong KICAD_SHARE")

cp_run_settings(out9 err9 res9
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=${long_value}")
cp_expect_error("${res9}" "${out9}" "2" "invalid_input" "limit_exceeded"
  "overlong timeout")

# PATH is not one of these settings. It has its own budget: case_limits.cmake.
cp_run_settings(out10 err10 res10
  "PATH=${long_value}" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=")
cp_assert_eq("${res10}" "0" "PATH above the setting budget (${err10})")
cp_json_assert_eq("${out10}" "machine_setting" "PATH above the setting budget"
  "toolchain" "selection_reason")

# The environment budget boundary: 8191 bytes is accepted, 8192 is over budget.
string(REPEAT "1" 8191 boundary_value)
cp_run_settings(out11 err11 res11
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=${boundary_value}")
cp_expect_error("${res11}" "${out11}" "7" "environment" "invalid_setting"
  "timeout at environment budget")

string(REPEAT "1" 8192 over_boundary_value)
cp_run_settings(out12 err12 res12
  "PATH=${base}/empty" "ProgramFiles=${base}/empty"
  "KICAD_CLI=${stub_cli}" "KICAD_SHARE=${stub_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS=${over_boundary_value}")
cp_expect_error("${res12}" "${out12}" "2" "invalid_input" "limit_exceeded"
  "timeout over environment budget")

cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}"
  "settings validation preservation")
message(STATUS "PASS installed_settings")
