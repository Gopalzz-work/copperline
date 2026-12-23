cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
# This case tests discovery, so a KiCad of the host stays a candidate.
cp_show_host_kicad()

set(base "${WORK}/k1-recorded-selection")
cp_make_empty("${base}")
cp_prepare_recorded_project("${base}/relocated/deep/project-copy")
cp_install_stub("${base}/k1-recorded" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_install_stub("${base}/k1-newer" "11.0.0"
  "0123456789abcdef0123456789abcdef01234567")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/relocated/deep/project-copy" before)
set(path_value "${base}/k1-newer/bin${CP_PATH_SEP}${base}/k1-recorded/bin")
string(REPLACE ";" "\\;" path_env "PATH=${path_value}")

cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "${path_env}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/relocated/deep/project-copy" --part R1)
cp_assert_eq("${res}" "0" "K1 recorded selection exit (${err})")
cp_json_assert_on("${out}" "ok" "ok")
cp_json_assert_eq("${out}" "kicad-10" "recorded profile id"
  "toolchain" "recorded" "profile_id")
cp_json_assert_eq("${out}" "10.0.8" "recorded build version"
  "toolchain" "recorded" "build" "version")
cp_json_assert_eq("${out}" "e432beac2668303194ba2040274f9e5efe773fc0"
  "recorded build commit" "toolchain" "recorded" "build" "commit")
cp_json_assert_eq("${out}" "fnv1a64:017782bc0b8fe57c" "recorded symbols"
  "toolchain" "recorded" "libraries" "symbols" "fingerprint")
cp_json_assert_eq("${out}" "fnv1a64:ac4e8c6b11d70a54" "recorded footprints"
  "toolchain" "recorded" "libraries" "footprints" "fingerprint")
cp_json_assert_eq("${out}" "10.0.8" "selected version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out}" "e432beac2668303194ba2040274f9e5efe773fc0"
  "selected commit" "toolchain" "selected" "commit")
cp_json_assert_eq("${out}" "10.0.8+e432beac2668303194ba2040274f9e5efe773fc0"
  "selected exact build" "toolchain" "selected" "exact_build")
cp_json_assert_eq("${out}" "supported" "selected compatibility"
  "toolchain" "selected" "compatibility")
cp_json_assert_eq("${out}" "recorded_profile" "selection reason"
  "toolchain" "selection_reason")
cp_json_assert_match("${out}" "k1-recorded/bin/kicad-cli" "selected recorded cli"
  "toolchain" "selected" "cli")
cp_json_assert_match("${out}" "k1-recorded/share/kicad" "selected recorded library root"
  "toolchain" "selected" "library_root")
cp_json_assert_eq("${out}" "fnv1a64:017782bc0b8fe57c" "selected symbols fingerprint"
  "toolchain" "selected" "libraries" "symbols" "fingerprint")
cp_json_assert_eq("${out}" "fnv1a64:ac4e8c6b11d70a54" "selected footprints fingerprint"
  "toolchain" "selected" "libraries" "footprints" "fingerprint")
cp_json_assert_match("${out}" "k1-recorded/share/kicad/symbols/Device.kicad_sym"
  "selected symbol sample path" "toolchain" "selected" "libraries" "symbols" "sample_path")
cp_json_assert_match("${out}" "k1-recorded/share/kicad/template/sym-lib-table"
  "selected symbol table path" "toolchain" "selected" "libraries" "symbols" "table")
cp_json_assert_match("${out}" "R_0603_1608Metric.kicad_mod"
  "selected footprint sample path"
  "toolchain" "selected" "libraries" "footprints" "sample_path")
cp_json_length("${out}" op_len "toolchain" "supported_operations")
cp_assert_eq("${op_len}" "4" "supported operations")
cp_json_assert_eq("${out}" "20260306" "adapter schematic format"
  "toolchain" "formats" "schematic")

cp_json_length("${out}" avail "toolchain" "available")
if(avail LESS 2)
  message(FATAL_ERROR "Expected both available installations, got ${avail}")
endif()
set(seen_recorded 0)
set(seen_newer 0)
math(EXPR last "${avail}-1")
foreach(i RANGE 0 ${last})
  string(JSON cli GET "${out}" "toolchain" "available" ${i} "cli")
  if(cli MATCHES "/k1-recorded/bin/kicad-cli")
    math(EXPR seen_recorded "${seen_recorded}+1")
    cp_json_assert_eq("${out}" "10.0.8" "recorded available version"
      "toolchain" "available" ${i} "version")
    cp_json_assert_on("${out}" "recorded available selected"
      "toolchain" "available" ${i} "selected")
    cp_json_assert_on("${out}" "recorded available match"
      "toolchain" "available" ${i} "recorded_match")
  elseif(cli MATCHES "/k1-newer/bin/kicad-cli")
    math(EXPR seen_newer "${seen_newer}+1")
    cp_json_assert_eq("${out}" "11.0.0" "newer available version"
      "toolchain" "available" ${i} "version")
    cp_json_assert_eq("${out}" "unsupported" "newer compatibility"
      "toolchain" "available" ${i} "compatibility")
    cp_json_assert_off("${out}" "newer not selected"
      "toolchain" "available" ${i} "selected")
  endif()
endforeach()
cp_assert_eq("${seen_recorded}" "1" "recorded candidate count")
cp_assert_eq("${seen_newer}" "1" "newer candidate count")

cp_snapshot("${base}/relocated/deep/project-copy" after)
cp_assert_unchanged("${before}" "${after}" "K1 recorded inspection")

set(path_value2 "${base}/k1-recorded/bin${CP_PATH_SEP}${base}/k1-newer/bin")
string(REPLACE ";" "\\;" path_env2 "PATH=${path_value2}")
cp_run("${base}/cwd" out3 err3 res3
  "${CMAKE_COMMAND}" -E env
  "${path_env2}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "${CLI}" inspect "${base}/relocated/deep/project-copy" --net VCC)
cp_assert_eq("${res3}" "0" "K1 reversed PATH exit (${err3})")
cp_json_assert_eq("${out3}" "recorded_profile" "reversed PATH selection reason"
  "toolchain" "selection_reason")
cp_json_assert_match("${out3}" "/k1-recorded/bin/kicad-cli" "reversed PATH selected cli"
  "toolchain" "selected" "cli")
cp_json_assert_on("${out3}" "reversed PATH selected flag"
  "toolchain" "selected" "selected")
cp_snapshot("${base}/relocated/deep/project-copy" after3)
cp_assert_unchanged("${before}" "${after3}" "K1 reversed PATH inspection")

# A multicall binary works only through its kicad-cli alias; both explicit
# selection and discovery must execute the alias while reporting the target.
if(UNIX AND NOT WIN32)
  set(multi_base "${base}/multi")
  cp_install_stub("${multi_base}/target" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  file(RENAME "${multi_base}/target/bin/kicad-cli"
    "${multi_base}/target/bin/multicall-tool")
  file(WRITE "${multi_base}/target/bin/stub-multicall" "multicall\n")
  file(MAKE_DIRECTORY "${multi_base}/alias/bin")
  file(COPY_FILE "${multi_base}/target/bin/stub-version.txt"
    "${multi_base}/alias/bin/stub-version.txt" ONLY_IF_DIFFERENT)
  file(COPY_FILE "${multi_base}/target/bin/stub-commit.txt"
    "${multi_base}/alias/bin/stub-commit.txt" ONLY_IF_DIFFERENT)
  file(WRITE "${multi_base}/alias/bin/stub-multicall" "multicall\n")
  file(CREATE_LINK "${multi_base}/target/bin/multicall-tool"
    "${multi_base}/alias/bin/kicad-cli" RESULT multi_link SYMBOLIC)
  if(multi_link STREQUAL "0" OR multi_link STREQUAL "")
    cp_prepare_project("${multi_base}/plain-project")
    cp_run("${base}/cwd" out_m1 err_m1 res_m1
      "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${multi_base}/alias/bin/kicad-cli"
      "KICAD_SHARE="
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "${CLI}" inspect "${multi_base}/plain-project" --part R1)
    cp_assert_eq("${res_m1}" "0" "multicall explicit exit (${err_m1})")
    cp_json_assert_eq("${out_m1}" "machine_setting"
      "multicall explicit selection reason" "toolchain" "selection_reason")
    cp_json_assert_eq("${out_m1}" "10.0.8"
      "multicall explicit version" "toolchain" "selected" "version")
    cp_json_assert_match("${out_m1}" "/multi/target/bin/multicall-tool"
      "multicall explicit reports canonical target"
      "toolchain" "selected" "cli")
    cp_prepare_recorded_project("${multi_base}/recorded-project")
    set(multi_path "${multi_base}/alias/bin")
    string(REPLACE ";" "\\;" multi_env "PATH=${multi_path}")
    cp_run("${base}/cwd" out_m2 err_m2 res_m2
      "${CMAKE_COMMAND}" -E env
      "${multi_env}"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI="
      "KICAD_SHARE="
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "${CLI}" inspect "${multi_base}/recorded-project" --part R1)
    cp_assert_eq("${res_m2}" "0" "multicall discovered exit (${err_m2})")
    cp_json_assert_eq("${out_m2}" "recorded_profile"
      "multicall discovered selection reason" "toolchain" "selection_reason")
    cp_json_assert_eq("${out_m2}" "10.0.8"
      "multicall discovered version" "toolchain" "selected" "version")
    cp_json_assert_match("${out_m2}" "/multi/target/bin/multicall-tool"
      "multicall discovered reports canonical target"
      "toolchain" "selected" "cli")
    cp_json_assert_match("${out_m2}" "/multi/target/share/kicad"
      "multicall discovered library root"
      "toolchain" "selected" "library_root")
  else()
    message(STATUS "SKIP multicall alias: symlink result ${multi_link}")
  endif()
endif()
message(STATUS "PASS installed_k1_recorded_selection")
