cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/posix-descriptors")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_stub_cli(stub_cli "${base}/stub")
cp_stub_share(stub_share "${base}/stub")
cp_snapshot("${base}/project" project_before)
cp_snapshot("${base}/stub" stub_before)

function(cp_run_closed script out_var err_var res_var)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "KICAD_CLI=${stub_cli}"
    "KICAD_SHARE=${stub_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "CP_CLI=${CLI}"
    "CP_PROJECT=${base}/project"
    "CP_CIRCUIT=${FIXTURES}/circuit-json/dual-follower.json"
    "CP_REQUIREMENTS=${FIXTURES}/requirements/requirements-ambiguous.json"
    /bin/bash -c "${script}"
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE res OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${res}" PARENT_SCOPE)
endfunction()

# Closed stdin must not collide with the subprocess capture descriptor.
set(close_stdin [=[exec 0<&-; exec "$CP_CLI" inspect "$CP_PROJECT" --part R1]=])
cp_run_closed("${close_stdin}" out1 err1 res1)
cp_assert_eq("${res1}" "0" "closed stdin exit (${err1})")
if(NOT "${err1}" STREQUAL "")
  message(FATAL_ERROR "closed stdin stderr not empty: ${err1}")
endif()
cp_json_assert_on("${out1}" "closed stdin ok" "ok")
cp_json_assert_eq("${out1}" "10.0.8" "closed stdin version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out1}" "R1" "closed stdin selection"
  "selection" "reference")

# Closed stderr must still produce the normal report.
set(close_stderr [=[exec 2>&-; exec "$CP_CLI" inspect "$CP_PROJECT" --part R1]=])
cp_run_closed("${close_stderr}" out2 err2 res2)
cp_assert_eq("${res2}" "0" "closed stderr exit")
cp_json_assert_on("${out2}" "closed stderr ok" "ok")
cp_json_assert_eq("${out2}" "10.0.8" "closed stderr version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out2}" "R1" "closed stderr selection"
  "selection" "reference")

# Closed stdout is an output write failure with exit 1.
set(close_stdout [=[exec 1>&-; exec "$CP_CLI" inspect "$CP_PROJECT" --part R1]=])
cp_run_closed("${close_stdout}" out3 err3 res3)
cp_assert_eq("${res3}" "1" "closed stdout write failure exit")
cp_assert_eq("${out3}" "" "closed stdout no report")

set(close_stdout_version [=[exec 1>&-; exec "$CP_CLI" --version]=])
cp_run_closed("${close_stdout_version}" out4 err4 res4)
cp_assert_eq("${res4}" "1" "closed stdout version exit")
cp_assert_eq("${out4}" "" "closed stdout version no output")
set(close_stdout_help [=[exec 1>&-; exec "$CP_CLI" --help]=])
cp_run_closed("${close_stdout_help}" out5 err5 res5)
cp_assert_eq("${res5}" "1" "closed stdout help exit")
cp_assert_eq("${out5}" "" "closed stdout help no output")
set(close_stdout_circuit [=[exec 1>&-; exec "$CP_CLI" inspect --circuit-json "$CP_CIRCUIT"]=])
cp_run_closed("${close_stdout_circuit}" out6 err6 res6)
cp_assert_eq("${res6}" "1" "closed stdout circuit exit")
cp_assert_eq("${out6}" "" "closed stdout circuit no output")
set(close_stdout_check [=[exec 1>&-; exec "$CP_CLI" check requirements "$CP_REQUIREMENTS"]=])
cp_run_closed("${close_stdout_check}" out7 err7 res7)
cp_assert_eq("${res7}" "1" "closed stdout check requirements exit")
cp_assert_eq("${out7}" "" "closed stdout check requirements no report")

execute_process(COMMAND "${CLI}" --version RESULT_VARIABLE ver_res
  OUTPUT_VARIABLE ver_out ERROR_VARIABLE ver_err TIMEOUT 10)
cp_assert_eq("${ver_res}" "0" "normal --version exit (${ver_err})")
cp_assert_match("${ver_out}" "copperline" "normal --version output")
execute_process(COMMAND "${CLI}" --help RESULT_VARIABLE help_res
  OUTPUT_VARIABLE help_out ERROR_VARIABLE help_err TIMEOUT 10)
cp_assert_eq("${help_res}" "0" "normal --help exit (${help_err})")
cp_assert_match("${help_out}" "Usage" "normal --help output")

cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}"
  "descriptor project preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}"
  "descriptor library preservation")
message(STATUS "PASS installed_posix_descriptors")
