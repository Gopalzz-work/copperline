include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/temp-confinement")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_make_empty("${base}/safetemp")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_stub_cli(stub_cli "${base}/stub")
cp_stub_share(stub_share "${base}/stub")
cp_snapshot("${base}/project" project_before)
cp_snapshot("${base}/stub" stub_before)

function(cp_run_temp temp_dir out_var err_var res_var)
  if(WIN32)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${stub_cli}"
      "KICAD_SHARE=${stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "TEMP=${temp_dir}"
      "TMP=${temp_dir}"
      "${CLI}" inspect "${base}/project" --part R1
      WORKING_DIRECTORY "${base}/cwd"
      RESULT_VARIABLE res OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
  else()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${stub_cli}"
      "KICAD_SHARE=${stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "TMPDIR=${temp_dir}"
      "${CLI}" inspect "${base}/project" --part R1
      WORKING_DIRECTORY "${base}/cwd"
      RESULT_VARIABLE res OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 30)
  endif()
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${res}" PARENT_SCOPE)
endfunction()

# Temp inside the project tree must be refused, not used as capture storage.
cp_run_temp("${base}/project" out1 err1 res1)
cp_expect_error("${res1}" "${out1}" "5" "external_tool_failure" "probe_failed"
  "temp inside project")
cp_json_assert_type("${out1}" "NULL" "temp project selected null"
  "toolchain" "selected")
cp_snapshot("${base}/project" first_after)
cp_assert_unchanged("${project_before}" "${first_after}"
  "temp inside project preservation")

# A nested directory inside the project tree must also be refused.
cp_prepare_project("${base}/project")
file(MAKE_DIRECTORY "${base}/project/tmp")
cp_snapshot("${base}/project" nested_before)
cp_run_temp("${base}/project/tmp" out2 err2 res2)
cp_expect_error("${res2}" "${out2}" "5" "external_tool_failure" "probe_failed"
  "temp inside project subdirectory")
cp_snapshot("${base}/project" nested_after)
cp_assert_unchanged("${nested_before}" "${nested_after}"
  "nested temp project preservation")

# Temp inside the library tree must also be refused.
cp_run_temp("${stub_share}" out3 err3 res3)
cp_expect_error("${res3}" "${out3}" "5" "external_tool_failure" "probe_failed"
  "temp inside library tree")

# A normal temp location outside the trees still works.
cp_run_temp("${base}/safetemp" out4 err4 res4)
cp_assert_eq("${res4}" "0" "safe temp location exit (${err4})")
cp_json_assert_on("${out4}" "safe temp ok" "ok")
cp_json_assert_eq("${out4}" "10.0.8" "safe temp selected version"
  "toolchain" "selected" "version")

cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${nested_before}" "${project_after}"
  "temp confinement project preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}"
  "temp confinement library preservation")
message(STATUS "PASS installed_temp_confinement")
