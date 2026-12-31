cmake_policy(SET CMP0054 NEW)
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

# On Windows, mapped-drive and UNC aliases must resolve to the same tree.
if(WIN32)
  set(junction_tmp "${base}/junction-temp")
  file(TO_NATIVE_PATH "${junction_tmp}" junction_tmp_native)
  file(TO_NATIVE_PATH "${base}/project" junction_project_native)
  execute_process(COMMAND cmd /c mklink /J "${junction_tmp_native}"
      "${junction_project_native}"
    RESULT_VARIABLE junction_result OUTPUT_QUIET ERROR_QUIET)
  if(NOT junction_result EQUAL 0)
    message(FATAL_ERROR "Windows temp confinement requires a directory junction for the project temp alias")
  endif()
  cp_snapshot("${base}/project" junction_before)
  cp_run_temp("${junction_tmp}" out_j err_j res_j)
  execute_process(COMMAND cmd /c rmdir "${junction_tmp_native}"
    RESULT_VARIABLE junction_remove_rc OUTPUT_QUIET ERROR_QUIET)
  if(NOT junction_remove_rc EQUAL 0)
    message(FATAL_ERROR "Windows temp confinement could not remove the project junction")
  endif()
  cp_expect_error("${res_j}" "${out_j}" "5" "external_tool_failure"
    "probe_failed" "junction temp inside project")
  cp_snapshot("${base}/project" junction_after)
  cp_assert_unchanged("${junction_before}" "${junction_after}"
    "junction temp project preservation")

  cp_prepare_project("${base}/mapped-project")
  file(MAKE_DIRECTORY "${base}/mapped-project/tmp")
  set(mapped_base "${base}/mapped-project")
  if(mapped_base MATCHES "^([A-Za-z]):/")
    set(base_drive "${CMAKE_MATCH_1}")
    string(REGEX REPLACE "^[A-Za-z]:" "X:" mapped_project "${mapped_base}")
    file(TO_NATIVE_PATH "${mapped_project}" mapped_project_native)
    file(TO_NATIVE_PATH "${base}/mapped-project/tmp" tmp_native)
    set(unc_share "\\\\localhost\\${base_drive}$")
    string(REPLACE "${base_drive}:\\" "\\\\localhost\\${base_drive}$\\"
      unc_tmp "${tmp_native}")
    set(mapped_drive "")
    foreach(candidate_drive X Y Z W V)
      if(mapped_drive STREQUAL "")
        execute_process(COMMAND net use "${candidate_drive}:"
          RESULT_VARIABLE drive_exists OUTPUT_QUIET ERROR_QUIET)
        if(NOT drive_exists EQUAL 0)
          execute_process(COMMAND net use "${candidate_drive}:" "${unc_share}"
              /persistent:no
            RESULT_VARIABLE map_result OUTPUT_QUIET ERROR_QUIET)
          if(map_result EQUAL 0)
            set(mapped_drive "${candidate_drive}")
          endif()
        endif()
      endif()
    endforeach()
    if(mapped_drive STREQUAL "")
      message(FATAL_ERROR "Windows mapped/UNC confinement requires a free drive letter")
    endif()
    string(REPLACE "X:" "${mapped_drive}:" mapped_project_native
      "${mapped_project_native}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${stub_cli}"
      "KICAD_SHARE=${stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "TEMP=${unc_tmp}"
      "TMP=${unc_tmp}"
      "${CLI}" inspect "${mapped_project_native}" --part R1
      WORKING_DIRECTORY "${base}/cwd"
      RESULT_VARIABLE mapped_res OUTPUT_VARIABLE mapped_out
      ERROR_VARIABLE mapped_err TIMEOUT 30)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${stub_cli}"
      "KICAD_SHARE=${stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "TEMP=${base}/safetemp"
      "TMP=${base}/safetemp"
      "${CLI}" inspect "${mapped_project_native}" --part R1
      WORKING_DIRECTORY "${base}/cwd"
      RESULT_VARIABLE mapped_ok_res OUTPUT_VARIABLE mapped_ok_out
      ERROR_VARIABLE mapped_ok_err TIMEOUT 30)
    execute_process(COMMAND net use "${mapped_drive}:" /delete /y
      RESULT_VARIABLE unmap_result OUTPUT_QUIET ERROR_QUIET)
    if(NOT unmap_result EQUAL 0)
      message(FATAL_ERROR "Windows mapped/UNC confinement could not remove mapped drive ${mapped_drive}:")
    endif()
    cp_expect_error("${mapped_res}" "${mapped_out}" "5"
      "external_tool_failure" "probe_failed"
      "UNC temp inside mapped project")
    cp_assert_eq("${mapped_ok_res}" "0"
      "mapped project with safe temp (${mapped_ok_err})")
    cp_json_assert_eq("${mapped_ok_out}" "10.0.8"
      "mapped project selected version" "toolchain" "selected" "version")
  else()
    message(FATAL_ERROR "Windows mapped/UNC confinement requires a drive-letter work path: ${base}")
  endif()
endif()

cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${nested_before}" "${project_after}"
  "temp confinement project preservation")
cp_snapshot("${base}/stub" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}"
  "temp confinement library preservation")
message(STATUS "PASS installed_temp_confinement")
