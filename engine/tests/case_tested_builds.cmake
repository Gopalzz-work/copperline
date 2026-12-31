cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/tested-builds")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_prepare_project("${base}/project")
cp_snapshot("${base}/project" project_before)

set(earlier "e432beac2668303194ba2040274f9e5efe773fc0")
set(official "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
set(ubuntu "0000000000000000000000000000000000000000")
set(other "3333333333333333333333333333333333333333")

function(cp_expect_tested name expected_version expected_commit)
  set(stub "${base}/${name}")
  set(label "${name} tested build")
  cp_install_stub("${stub}" "${expected_version}" "${expected_commit}")
  cp_snapshot("${stub}" before)
  cp_run_stub("${stub}" "${base}/empty" "${base}/cwd" out err res
    inspect "${base}/project" --part R1)
  cp_assert_eq("${res}" "0" "${label} exit (${err})")
  if(NOT "${err}" STREQUAL "")
    message(FATAL_ERROR "${label} stderr not empty: ${err}")
  endif()
  cp_json_assert_on("${out}" "${label} ok" "ok")
  cp_json_assert_eq("${out}" "${expected_version}" "${label} version"
    "toolchain" "selected" "version")
  cp_json_assert_eq("${out}" "${expected_commit}" "${label} commit"
    "toolchain" "selected" "commit")
  cp_json_assert_eq("${out}" "${expected_version}+${expected_commit}"
    "${label} exact build" "toolchain" "selected" "exact_build")
  cp_json_assert_eq("${out}" "supported" "${label} compatibility"
    "toolchain" "selected" "compatibility")
  cp_json_assert_on("${out}" "${label} supported"
    "toolchain" "selected" "supported")
  cp_json_assert_eq("${out}" "machine_setting" "${label} selection reason"
    "toolchain" "selection_reason")
  cp_json_assert_eq("${out}" "R1" "${label} selection"
    "selection" "reference")
  cp_json_assert_eq("${out}" "ok" "${label} symbols"
    "toolchain" "selected" "libraries" "symbols" "status")
  cp_json_assert_eq("${out}" "ok" "${label} footprints"
    "toolchain" "selected" "libraries" "footprints" "status")
  cp_snapshot("${stub}" after)
  cp_assert_unchanged("${before}" "${after}" "${label} preservation")
endfunction()

cp_expect_tested("official" "10.0.9" "${official}")
cp_expect_tested("ubuntu" "10.0.9" "${ubuntu}")
# The release before it stays usable, so that a project can move from it.
cp_expect_tested("earlier-official" "10.0.8" "${earlier}")
cp_expect_tested("earlier-ubuntu" "10.0.8" "${ubuntu}")

set(rejected "${base}/rejected")
cp_install_stub("${rejected}" "10.0.9" "${other}")
cp_snapshot("${rejected}" rejected_before)
cp_run_stub("${rejected}" "${base}/empty" "${base}/cwd" out_r err_r res_r
  inspect "${base}/project" --part R1)
cp_expect_error("${res_r}" "${out_r}" "7" "environment" "unsupported_version"
  "unverified commit")
cp_json_find_cli(idx "${out_r}" "/rejected/bin/kicad-cli")
if(idx LESS 0)
  message(FATAL_ERROR "Expected the unverified candidate in available list")
endif()
cp_json_assert_eq("${out_r}" "${other}" "unverified commit reported"
  "toolchain" "available" ${idx} "commit")
cp_json_assert_eq("${out_r}" "10.0.9+${other}" "unverified exact build"
  "toolchain" "available" ${idx} "exact_build")
cp_json_assert_eq("${out_r}" "unverified_build" "unverified compatibility"
  "toolchain" "available" ${idx} "compatibility")
cp_json_assert_off("${out_r}" "unverified not supported"
  "toolchain" "available" ${idx} "supported")
cp_json_assert_off("${out_r}" "unverified libraries not checked"
  "toolchain" "available" ${idx} "libraries_checked")
cp_json_assert_type("${out_r}" "NULL" "unverified selected null"
  "toolchain" "selected")
string(JSON recovery GET "${out_r}" "error" "recovery")
if(NOT "${recovery}" MATCHES "${official}" OR
   NOT "${recovery}" MATCHES "${ubuntu}")
  message(FATAL_ERROR "unverified build recovery must name both tested builds: ${recovery}")
endif()
foreach(build "10.0.9+${official}" "10.0.8+${earlier}")
  string(FIND "${recovery}" "${build}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "unverified build recovery must name ${build}: ${recovery}")
  endif()
endforeach()
# The list has builds of two releases, so the text before it names no release.
if("${recovery}" MATCHES "KiCad [0-9.]+ build")
  message(FATAL_ERROR "unverified build recovery names one release: ${recovery}")
endif()
cp_snapshot("${rejected}" rejected_after)
cp_assert_unchanged("${rejected_before}" "${rejected_after}"
  "unverified build preservation")

set(newer "${base}/newer")
cp_install_stub("${newer}" "10.0.10" "${ubuntu}")
cp_run_stub("${newer}" "${base}/empty" "${base}/cwd" out_n err_n res_n
  inspect "${base}/project" --part R1)
cp_expect_error("${res_n}" "${out_n}" "7" "environment" "unsupported_version"
  "other version with tested commit")
cp_json_find_cli(newer_idx "${out_n}" "/newer/bin/kicad-cli")
if(newer_idx LESS 0)
  message(FATAL_ERROR "Expected the newer-version candidate in available list")
endif()
cp_json_assert_eq("${out_n}" "10.0.10" "newer version reported"
  "toolchain" "available" ${newer_idx} "version")
cp_json_assert_eq("${out_n}" "unsupported" "newer version compatibility"
  "toolchain" "available" ${newer_idx} "compatibility")
cp_json_assert_off("${out_n}" "newer version not supported"
  "toolchain" "available" ${newer_idx} "supported")
cp_json_assert_type("${out_n}" "NULL" "newer version selected null"
  "toolchain" "selected")

# The package builds of two releases have the same commit text. Only the version
# and the commit together identify a build.
foreach(pair "crossed-new=10.0.9=${earlier}" "crossed-old=10.0.8=${official}")
  string(REPLACE "=" ";" pair "${pair}")
  list(GET pair 0 name)
  list(GET pair 1 pair_version)
  list(GET pair 2 pair_commit)
  cp_install_stub("${base}/${name}" "${pair_version}" "${pair_commit}")
  cp_run_stub("${base}/${name}" "${base}/empty" "${base}/cwd" out_x err_x res_x
    inspect "${base}/project" --part R1)
  cp_expect_error("${res_x}" "${out_x}" "7" "environment" "unsupported_version"
    "${name}")
  cp_json_find_cli(pair_idx "${out_x}" "/${name}/bin/kicad-cli")
  if(pair_idx LESS 0)
    message(FATAL_ERROR "Expected ${name} in available list")
  endif()
  cp_json_assert_eq("${out_x}" "unverified_build" "${name} compatibility"
    "toolchain" "available" ${pair_idx} "compatibility")
endforeach()

# Run without KICAD_CLI, with only these installations on PATH.
function(cp_run_found project)
  set(path_value "")
  foreach(name IN LISTS ARGN)
    list(APPEND path_value "${base}/${name}/bin")
  endforeach()
  list(JOIN path_value "${CP_PATH_SEP}" path_value)
  string(REPLACE ";" "\\;" path_env "PATH=${path_value}")
  cp_run("${base}/cwd" out err res
    "${CMAKE_COMMAND}" -E env
    "${path_env}" "ProgramFiles=${base}/empty" "KICAD_CLI=" "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${project}" --part R1)
  set(out "${out}" PARENT_SCOPE)
  set(res "${res}" PARENT_SCOPE)
endfunction()

# Two supported releases and no record: Copperline does not take the newest one.
cp_run_found("${base}/project" ubuntu earlier-ubuntu)
cp_expect_error("${res}" "${out}" "7" "environment" "ambiguous_toolchain"
  "two releases without a record")

# A record of the older release selects it, although the commit text is equal.
cp_prepare_project("${base}/recorded")
file(READ "${FIXTURES}/toolchain-recorded.json" record)
string(REPLACE "${earlier}" "${ubuntu}" record "${record}")
file(WRITE "${base}/recorded/copperline-toolchain.json" "${record}")
cp_run_found("${base}/recorded" ubuntu earlier-ubuntu)
cp_assert_eq("${res}" "0" "recorded older release exit (${out})")
cp_json_assert_eq("${out}" "10.0.8+${ubuntu}" "recorded older release"
  "toolchain" "selected" "exact_build")
# The reason depends on the KiCad of the host, which can be the recorded build
# with other libraries. The newer release must never replace the recorded one.
cp_run_found("${base}/recorded" ubuntu)
cp_assert_eq("${res}" "7" "only the newer release, exit (${out})")
cp_json_assert_type("${out}" "NULL" "only the newer release, selected null"
  "toolchain" "selected")
cp_json_find_cli(only_idx "${out}" "/ubuntu/bin/kicad-cli")
if(only_idx LESS 0)
  message(FATAL_ERROR "Expected the newer release in available list")
endif()
cp_json_assert_off("${out}" "only the newer release, not selected"
  "toolchain" "available" ${only_idx} "selected")

# No host can have this build: the older version with the newer release's commit.
# So the reason is the same on each host.
cp_prepare_project("${base}/recorded-crossed")
string(REPLACE "${ubuntu}" "${official}" crossed "${record}")
file(WRITE "${base}/recorded-crossed/copperline-toolchain.json" "${crossed}")
cp_run_found("${base}/recorded-crossed" official)
cp_expect_error("${res}" "${out}" "7" "environment" "recorded_missing"
  "older version with the commit of the newer release")

cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}"
  "tested builds project preservation")
message(STATUS "PASS installed_tested_builds")
