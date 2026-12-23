cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

if(NOT DEFINED REAL_KICAD_COMMIT OR "${REAL_KICAD_COMMIT}" STREQUAL "")
  message(FATAL_ERROR "REAL_KICAD_COMMIT is required")
endif()

set(base "${WORK}/real-kicad")
cp_make_empty("${base}")
cp_private_temp("${base}")
cp_prepare_project("${base}/project")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
file(GLOB boards "${base}/project/*.kicad_pcb")
if(boards)
  message(FATAL_ERROR "Fixture must not contain a board file: ${boards}")
endif()
cp_snapshot("${base}/project" before)

cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${REAL_KICAD_CLI}"
  "KICAD_SHARE=${REAL_KICAD_SHARE}"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_assert_eq("${res}" "0" "real KiCad inspect exit (${err})")
if(NOT "${err}" STREQUAL "")
  message(FATAL_ERROR "real KiCad inspect stderr not empty: ${err}")
endif()

cp_json_assert_on("${out}" "ok" "ok")
cp_json_assert_eq("${out}" "copperline.inspect.v1" "schema" "schema")
cp_json_assert_eq("${out}" "inspect-mini" "project name" "project" "name")
cp_json_assert_eq("${out}" "3" "project version" "project" "project_version")
cp_json_assert_eq("${out}" "20260306" "schematic format" "project" "schematic_format")
cp_json_assert_eq("${out}" "2" "sheet count" "project" "sheet_count")
cp_json_assert_eq("${out}" "2" "parts count" "project" "parts_count")
cp_json_assert_eq("${out}" "3" "nets count" "project" "nets_count")
cp_json_assert_eq("${out}" "Power" "child sheet" "sheets" 1 "name")
cp_json_assert_eq("${out}" "R1" "part reference" "selection" "reference")
cp_json_assert_eq("${out}" "10k" "part value" "selection" "value")
cp_json_assert_eq("${out}" "supported" "compatibility"
  "toolchain" "selected" "compatibility")
cp_json_assert_eq("${out}" "10.0.9" "kicad version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out}" "${REAL_KICAD_COMMIT}" "kicad commit"
  "toolchain" "selected" "commit")
cp_json_assert_eq("${out}" "10.0.9+${REAL_KICAD_COMMIT}" "kicad exact build"
  "toolchain" "selected" "exact_build")
cp_json_assert_on("${out}" "kicad supported" "toolchain" "selected" "supported")
cp_json_assert_eq("${out}" "ok" "symbol library status"
  "toolchain" "selected" "libraries" "symbols" "status")
cp_json_assert_eq("${out}" "Device:R" "symbol sample"
  "toolchain" "selected" "libraries" "symbols" "sample_id")
cp_json_assert_eq("${out}" "20251024" "symbol format"
  "toolchain" "selected" "libraries" "symbols" "sample_format")
cp_json_assert_on("${out}" "symbol sample found"
  "toolchain" "selected" "libraries" "symbols" "sample_found")
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "symbol fingerprint"
  "toolchain" "selected" "libraries" "symbols" "fingerprint")
cp_json_assert_eq("${out}" "ok" "footprint library status"
  "toolchain" "selected" "libraries" "footprints" "status")
cp_json_assert_eq("${out}" "Resistor_SMD:R_0603_1608Metric" "footprint sample"
  "toolchain" "selected" "libraries" "footprints" "sample_id")
cp_json_assert_eq("${out}" "20260206" "footprint format"
  "toolchain" "selected" "libraries" "footprints" "sample_format")
cp_json_assert_on("${out}" "footprint sample found"
  "toolchain" "selected" "libraries" "footprints" "sample_found")
cp_json_assert_match("${out}" "^fnv1a64:[0-9a-f]+$" "footprint fingerprint"
  "toolchain" "selected" "libraries" "footprints" "fingerprint")
cp_json_assert_match("${out}" "Project inspect-mini version 3" "summary" "summary")

cp_run("${base}/cwd" out_net err_net res_net
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${REAL_KICAD_CLI}"
  "KICAD_SHARE=${REAL_KICAD_SHARE}"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --net VCC)
cp_assert_eq("${res_net}" "0" "real KiCad net inspect exit (${err_net})")
cp_json_assert_eq("${out_net}" "net" "net kind" "selection" "kind")
cp_json_assert_on("${out_net}" "net found" "selection" "found")
cp_json_assert_eq("${out_net}" "2" "net occurrences"
  "selection" "occurrence_count")

cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "real KiCad inspection")

get_filename_component(result_dir "${REAL_JSON}" DIRECTORY)
file(MAKE_DIRECTORY "${result_dir}")
file(WRITE "${REAL_JSON}" "${out}")
message(STATUS "PASS installed_real_kicad")
