cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
# This case tests discovery, so a KiCad of the host stays a candidate.
cp_show_host_kicad()

set(base "${WORK}/k1-ambiguous")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/stub-a" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/stub-b" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)
set(path_value "${base}/stub-a/bin${CP_PATH_SEP}${base}/stub-b/bin")
string(REPLACE ";" "\\;" path_env "PATH=${path_value}")

cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "${path_env}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_expect_error("${res}" "${out}" "7" "environment" "ambiguous_toolchain"
  "ambiguous installs")
cp_json_length("${out}" avail "toolchain" "available")
if(avail LESS 2)
  message(FATAL_ERROR "Expected at least two candidates, got ${avail}")
endif()
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")
foreach(label a b)
  cp_json_find_cli(idx "${out}" "/stub-${label}/bin/kicad-cli")
  if(idx LESS 0)
    message(FATAL_ERROR "Expected stub-${label} in available list")
  endif()
  cp_json_assert_on("${out}" "stub-${label} supported"
    "toolchain" "available" ${idx} "supported")
  cp_json_assert_off("${out}" "stub-${label} not selected"
    "toolchain" "available" ${idx} "selected")
endforeach()

cp_run("${base}/cwd" out2 err2 res2
  "${CMAKE_COMMAND}" -E env
  "${path_env}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/stub-b/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/stub-b/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_assert_eq("${res2}" "0" "explicit selection resolves ambiguity (${err2})")
cp_json_assert_eq("${out2}" "machine_setting" "explicit selection reason"
  "toolchain" "selection_reason")
cp_json_assert_match("${out2}" "stub-b/bin/kicad-cli" "explicit selected cli"
  "toolchain" "selected" "cli")
cp_json_assert_on("${out2}" "explicit selected flag"
  "toolchain" "selected" "selected")

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "ambiguous preservation")
message(STATUS "PASS installed_k1_ambiguous")
