cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
# This case tests discovery, so a KiCad of the host stays a candidate.
cp_show_host_kicad()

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

# --- The fixed paths of discovery, and the test aid that hides them --------
# The list of the test aid must be the list of the engine.
if(NOT WIN32)
  foreach(file IN ITEMS engine/src/platform/posix.c
      engine/tests/hide_host_kicad.c)
    file(READ "${SOURCE_DIR}/${file}" text)
    string(REGEX MATCHALL "\"/[^\"\n]*/kicad-cli\"" paths "${text}")
    string(REPLACE "\"" "" paths "${paths}")
    list(LENGTH paths count)
    if(count LESS 5)
      message(FATAL_ERROR "no fixed discovery paths in ${file}: ${paths}")
    endif()
    if(DEFINED fixed_paths)
      cp_assert_eq("${paths}" "${fixed_paths}" "fixed paths of the test aid")
    endif()
    set(fixed_paths "${paths}")
  endforeach()
  set(installed "")
  foreach(path IN LISTS fixed_paths)
    if(EXISTS "${path}" AND NOT IS_DIRECTORY "${path}")
      file(REAL_PATH "${path}" real_path)
      list(APPEND installed "${real_path}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES installed)
  list(LENGTH installed installed_count)

  # Discovery finds each KiCad in a fixed path. Hiding removes these, and a
  # KiCad on PATH stays.
  function(cp_expect_discovered path expected label)
    cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}" -E env "PATH=${path}"
      "KICAD_CLI=" "KICAD_SHARE=" "${DISCOVERY_PROBE}" --discover)
    cp_assert_eq("${res}" "0" "${label} exit (${err})")
    cp_assert_eq("${out}" "discovered=${expected}\n" "${label}")
  endfunction()
  math(EXPR with_path "${installed_count}+1")
  cp_expect_discovered("${base}/empty" "${installed_count}" "fixed paths")
  cp_expect_discovered("${base}/host-stub/bin" "${with_path}"
    "fixed paths and PATH")
  if(NOT "${HOST_KICAD_HIDER}" STREQUAL ""
     AND NOT "${HOST_KICAD_HIDER}" MATCHES "[ :]")
    cp_hide_host_kicad()
    cp_expect_discovered("${base}/empty" 0 "hidden fixed paths")
    cp_expect_discovered("${base}/host-stub/bin" 1 "hidden fixed paths and PATH")
    # A command of a synthetic case has its stub as the only candidate.
    cp_run_stub("${base}/host-stub" "${base}/empty" "${base}/cwd" out err res
      inspect "${base}/project" --part R1)
    cp_assert_eq("${res}" "0" "hidden host exit (${err})")
    cp_json_length("${out}" candidates "toolchain" "available")
    cp_assert_eq("${candidates}" "1" "hidden host candidates")
    cp_show_host_kicad()
    cp_expect_discovered("${base}/empty" "${installed_count}"
      "fixed paths after hiding")
  endif()
  message(STATUS "KiCad in fixed paths of this host: ${installed_count}")
endif()
message(STATUS "PASS installed_s6_missing_cli")
