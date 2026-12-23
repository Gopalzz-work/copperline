cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
# This case tests discovery, so a KiCad of the host stays a candidate.
cp_show_host_kicad()

set(base "${WORK}/k1-recorded-missing")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_prepare_project("${base}/project-mismatch")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/project-mismatch/copperline-toolchain.json" ONLY_IF_DIFFERENT)
file(READ "${base}/project-mismatch/copperline-toolchain.json" profile)
# Use an unavailable recorded build so the test is independent of host KiCad.
string(REPLACE "\"10.0.8\"" "\"10.0.10\"" profile "${profile}")
string(REPLACE "\"e432beac2668303194ba2040274f9e5efe773fc0\""
  "\"2222222222222222222222222222222222222222\"" profile "${profile}")
file(WRITE "${base}/project/copperline-toolchain.json" "${profile}")
cp_install_stub("${base}/newer" "11.0.0"
  "0123456789abcdef0123456789abcdef01234567")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" before)

cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/newer/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_expect_error("${res}" "${out}" "7" "environment" "recorded_missing"
  "recorded build missing")
cp_json_assert_eq("${out}" "10.0.10" "recorded build version"
  "toolchain" "recorded" "build" "version")
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")
cp_json_find_cli(newer_idx "${out}" "/newer/bin/kicad-cli")
if(newer_idx LESS 0)
  message(FATAL_ERROR "Expected the newer stub candidate in available list")
endif()
cp_json_assert_eq("${out}" "11.0.0" "available newer version"
  "toolchain" "available" ${newer_idx} "version")
cp_json_assert_off("${out}" "available newer not selected"
  "toolchain" "available" ${newer_idx} "selected")
cp_snapshot("${base}/project" after)
cp_assert_unchanged("${before}" "${after}" "recorded missing preservation")

cp_install_stub("${base}/mismatch" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(APPEND "${base}/mismatch/share/kicad/symbols/Device.kicad_sym" "\n")
cp_snapshot("${base}/project-mismatch" mismatch_before)
cp_snapshot("${base}/mismatch" mismatch_stub_before)
cp_run("${base}/cwd" out2 err2 res2
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/mismatch/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project-mismatch" --part R1)
cp_expect_error("${res2}" "${out2}" "7" "environment" "library_mismatch"
  "recorded library mismatch")
cp_json_assert_type("${out2}" "NULL" "selected null on mismatch"
  "toolchain" "selected")
cp_json_find_cli(mismatch_idx "${out2}" "/mismatch/bin/kicad-cli")
if(mismatch_idx LESS 0)
  message(FATAL_ERROR "Expected the mismatch stub candidate in available list")
endif()
cp_json_assert_on("${out2}" "mismatch supported"
  "toolchain" "available" ${mismatch_idx} "supported")
cp_json_assert_off("${out2}" "mismatch not recorded"
  "toolchain" "available" ${mismatch_idx} "recorded_match")
cp_snapshot("${base}/project-mismatch" mismatch_after)
cp_assert_unchanged("${mismatch_before}" "${mismatch_after}"
  "library mismatch project preservation")
cp_snapshot("${base}/mismatch" mismatch_stub_after)
cp_assert_unchanged("${mismatch_stub_before}" "${mismatch_stub_after}"
  "library mismatch stub preservation")

cp_install_stub("${base}/compat" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_run("${base}/cwd" out3 err3 res3
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/compat/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/compat/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project" --part R1)
cp_assert_eq("${res3}" "0" "explicit preview over recorded missing (${err3})")
cp_json_assert_eq("${out3}" "machine_setting" "explicit preview selection"
  "toolchain" "selection_reason")
cp_json_assert_eq("${out3}" "10.0.8" "explicit preview version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out3}" "10.0.10" "recorded build remains reported"
  "toolchain" "recorded" "build" "version")
cp_snapshot("${base}/project" after3)
cp_assert_unchanged("${before}" "${after3}" "explicit preview preservation")

# A footprint-only fingerprint mismatch reports the footprint field and values.
cp_prepare_project("${base}/project-footprint-mismatch")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/project-footprint-mismatch/copperline-toolchain.json"
  ONLY_IF_DIFFERENT)
file(READ "${base}/project-footprint-mismatch/copperline-toolchain.json"
  fp_profile)
string(REPLACE "fnv1a64:ac4e8c6b11d70a54" "fnv1a64:ac4e8c6b11d70a55"
  fp_profile "${fp_profile}")
file(WRITE "${base}/project-footprint-mismatch/copperline-toolchain.json"
  "${fp_profile}")
cp_install_stub("${base}/fp-mismatch" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_run("${base}/cwd" out_fp err_fp res_fp
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/fp-mismatch/bin"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE=${base}/fp-mismatch/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/project-footprint-mismatch" --part R1)
cp_expect_error("${res_fp}" "${out_fp}" "7" "environment"
  "library_mismatch" "footprint-only fingerprint mismatch")
string(JSON fp_message GET "${out_fp}" "error" "message")
cp_assert_match("${fp_message}" "footprints"
  "footprint mismatch identifies footprints")
cp_assert_match("${fp_message}" "ac4e8c6b11d70a55"
  "footprint mismatch reports recorded fingerprint")
cp_assert_match("${fp_message}" "ac4e8c6b11d70a54"
  "footprint mismatch reports installed fingerprint")
cp_json_assert_type("${out_fp}" "NULL" "footprint mismatch selected null"
  "toolchain" "selected")
message(STATUS "PASS installed_k1_recorded_missing")
