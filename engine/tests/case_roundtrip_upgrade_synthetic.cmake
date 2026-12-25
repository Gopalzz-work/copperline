cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/roundtrip-upgrade")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
set(official "e432beac2668303194ba2040274f9e5efe773fc0")
set(ubuntu "0000000000000000000000000000000000000000")
cp_install_stub("${base}/stub-official" "10.0.8" "${official}")
cp_install_stub("${base}/stub-ubuntu" "10.0.8" "${ubuntu}")
cp_install_stub("${base}/upgrade" "10.0.8" "${official}")
file(WRITE "${base}/upgrade/bin/stub-upgrade" "upgrade\n")
cp_install_stub("${base}/upgrade-noop" "10.0.8" "${official}")
file(WRITE "${base}/upgrade-noop/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/upgrade-noop/bin/stub-upgrade-noop" "noop\n")
cp_install_stub("${base}/upgrade-corrupt" "10.0.8" "${official}")
file(WRITE "${base}/upgrade-corrupt/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/upgrade-corrupt/bin/stub-upgrade-corrupt" "corrupt\n")

set(fixture_files
  roundtrip-mini.kicad_pro
  roundtrip-mini.kicad_sch
  power.kicad_sch
  nested/leaf.kicad_sch
  roundtrip-local.kicad_sym
  sym-lib-table
  roundtrip-mini.kicad_dru)
set(sheet_files
  roundtrip-mini.kicad_sch
  power.kicad_sch
  nested/leaf.kicad_sch)

function(cp_make_old_project destination)
  cp_prepare_roundtrip_project("${destination}")
  foreach(sheet IN LISTS sheet_files)
    file(READ "${destination}/${sheet}" content)
    string(REPLACE "(version 20260306)" "(version 20231120)" content "${content}")
    file(WRITE "${destination}/${sheet}" "${content}")
  endforeach()
endfunction()

function(cp_upgrade_write_repeat path total)
  string(REPEAT "B" 1048576 unit)
  file(REMOVE "${path}")
  set(left "${total}")
  while(left GREATER 0)
    if(left GREATER_EQUAL 1048576)
      file(APPEND "${path}" "${unit}")
      math(EXPR left "${left}-1048576")
    else()
      string(SUBSTRING "${unit}" 0 "${left}" tail)
      file(APPEND "${path}" "${tail}")
      set(left 0)
    endif()
  endwhile()
endfunction()

function(cp_upgrade_tree_bytes directory out_var)
  file(GLOB_RECURSE entries LIST_DIRECTORIES false RELATIVE "${directory}"
    "${directory}/*")
  set(total 0)
  foreach(rel IN LISTS entries)
    file(SIZE "${directory}/${rel}" entry_size)
    math(EXPR total "${total}+${entry_size}")
  endforeach()
  set(${out_var} "${total}" PARENT_SCOPE)
endfunction()

function(cp_upgrade_fill_to_total directory target_size)
  cp_upgrade_tree_bytes("${directory}" used)
  math(EXPR remaining "${target_size}-${used}")
  if(remaining LESS 0)
    message(FATAL_ERROR "Target tree size is below fixture size: ${remaining}")
  endif()
  set(written 0)
  set(index 1)
  while(written LESS remaining)
    math(EXPR left "${remaining}-${written}")
    if(left GREATER 16777216)
      set(chunk 16777216)
    else()
      set(chunk "${left}")
    endif()
    cp_upgrade_write_repeat("${directory}/filler-${index}.bin" "${chunk}")
    math(EXPR written "${written}+${chunk}")
    math(EXPR index "${index}+1")
  endwhile()
endfunction()

# Restoring a source project-local state file must propagate close failures on
# both handles as write_failed without publishing output.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_stub_cli(prl_stub_cli "${base}/upgrade")
  cp_stub_share(prl_stub_share "${base}/upgrade")
  foreach(role source destination)
    cp_make_old_project("${base}/close-prl-${role}")
    file(WRITE "${base}/close-prl-${role}/roundtrip-mini.kicad_prl" "(state)\n")
    cp_snapshot("${base}/close-prl-${role}" close_prl_${role}_before)
    cp_run("${base}/cwd" out_prl err_prl res_prl
      "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${prl_stub_cli}"
      "KICAD_SHARE=${prl_stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "COPPERLINE_TEST_FAIL_CLOSE=${role}:roundtrip-mini.kicad_prl:2"
      "${FAULT_CLI}" roundtrip "${base}/close-prl-${role}"
      --copy "${base}/copy-close-prl-${role}" --convert)
    cp_expect_error("${res_prl}" "${out_prl}" "1" "io_error" "write_failed"
      "prl close failure ${role}")
    cp_assert_empty_stderr("${err_prl}" "prl close failure ${role}")
    cp_assert_no_partial_output("${base}/copy-close-prl-${role}"
      "prl close failure ${role}")
    cp_snapshot("${base}/close-prl-${role}" close_prl_${role}_after)
    cp_assert_unchanged("${close_prl_${role}_before}" "${close_prl_${role}_after}"
      "prl close failure ${role} source preservation")
  endforeach()
endif()

# N4: close failures on profile open, comparison and write classify as
# write_failed with no output and an intact source.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_stub_cli(profile_close_cli "${base}/stub-ubuntu")
  cp_stub_share(profile_close_share "${base}/stub-ubuntu")
  foreach(slot 1 2)
    cp_prepare_roundtrip_project("${base}/profile-close-source-${slot}")
    file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
      "${base}/profile-close-source-${slot}/copperline-toolchain.json")
    cp_snapshot("${base}/profile-close-source-${slot}" profile_src_${slot}_before)
    cp_run("${base}/cwd" out_pcs err_pcs res_pcs
      "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${profile_close_cli}"
      "KICAD_SHARE=${profile_close_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "COPPERLINE_TEST_FAIL_CLOSE=source:copperline-toolchain.json:${slot}"
      "${FAULT_CLI}" roundtrip "${base}/profile-close-source-${slot}"
      --copy "${base}/copy-profile-close-source-${slot}" --toolchain-only)
    cp_expect_error("${res_pcs}" "${out_pcs}" "1" "io_error" "write_failed"
      "profile source close failure ${slot}")
    cp_assert_empty_stderr("${err_pcs}" "profile source close failure ${slot}")
    cp_assert_no_partial_output("${base}/copy-profile-close-source-${slot}"
      "profile source close failure ${slot}")
    cp_snapshot("${base}/profile-close-source-${slot}" profile_src_${slot}_after)
    cp_assert_unchanged("${profile_src_${slot}_before}"
      "${profile_src_${slot}_after}"
      "profile source close failure ${slot} source preservation")
  endforeach()
  cp_prepare_roundtrip_project("${base}/profile-close-destination")
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${base}/profile-close-destination/copperline-toolchain.json")
  cp_snapshot("${base}/profile-close-destination" profile_dst_before)
  cp_run("${base}/cwd" out_pcd err_pcd res_pcd
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${profile_close_cli}"
    "KICAD_SHARE=${profile_close_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_FAIL_CLOSE=destination:copperline-toolchain.json:1"
    "${FAULT_CLI}" roundtrip "${base}/profile-close-destination"
    --copy "${base}/copy-profile-close-destination" --toolchain-only)
  cp_expect_error("${res_pcd}" "${out_pcd}" "1" "io_error" "write_failed"
    "profile destination close failure")
  cp_assert_empty_stderr("${err_pcd}" "profile destination close failure")
  cp_assert_no_partial_output("${base}/copy-profile-close-destination"
    "profile destination close failure")
  cp_snapshot("${base}/profile-close-destination" profile_dst_after)
  cp_assert_unchanged("${profile_dst_before}" "${profile_dst_after}"
    "profile destination close failure source preservation")
endif()

# N2: successful conversion refuses unexpected tool files and non-sheet
# modifications or deletions, with no partial output.
foreach(case_name extra modify delete)
  cp_make_old_project("${base}/n2-${case_name}-src")
  cp_install_stub("${base}/n2-${case_name}" "10.0.8" "${official}")
  file(WRITE "${base}/n2-${case_name}/bin/stub-upgrade" "upgrade\n")
  if(case_name STREQUAL "extra")
    file(WRITE "${base}/n2-${case_name}/bin/stub-upgrade-extra" "extra\n")
  elseif(case_name STREQUAL "modify")
    file(WRITE "${base}/n2-${case_name}/bin/stub-upgrade-modify" "modify\n")
  else()
    file(WRITE "${base}/n2-${case_name}/bin/stub-upgrade-delete" "delete\n")
  endif()
  cp_snapshot("${base}/n2-${case_name}-src" n2_${case_name}_before)
  cp_run_stub("${base}/n2-${case_name}" "${base}/empty" "${base}/cwd"
    out_n2 err_n2 res_n2
    roundtrip "${base}/n2-${case_name}-src"
    --copy "${base}/copy-n2-${case_name}" --convert)
  cp_expect_error("${res_n2}" "${out_n2}" "5" "external_tool_failure"
    "conversion_mismatch" "N2 ${case_name} tool output")
  cp_assert_empty_stderr("${err_n2}" "N2 ${case_name} tool output")
  cp_assert_no_partial_output("${base}/copy-n2-${case_name}"
    "N2 ${case_name} tool output")
  cp_snapshot("${base}/n2-${case_name}-src" n2_${case_name}_after)
  cp_assert_unchanged("${n2_${case_name}_before}" "${n2_${case_name}_after}"
    "N2 ${case_name} tool output source preservation")
endforeach()

# N3: staging root replacement during cleanup is refused without deleting the
# unowned replacement tree.
cp_make_old_project("${base}/n3-root-swap-src")
cp_install_stub("${base}/n3-root-swap" "10.0.8" "${official}")
file(WRITE "${base}/n3-root-swap/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/n3-root-swap/bin/stub-upgrade-fail" "fail\n")
set(n3_root_aside "${base}/n3-root-swap-aside")
cp_snapshot("${base}/n3-root-swap-src" n3_root_swap_before)
cp_stub_cli(n3_root_cli "${base}/n3-root-swap")
cp_stub_share(n3_root_share "${base}/n3-root-swap")
cp_run("${base}/cwd" out_n3r err_n3r res_n3r
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${n3_root_cli}"
  "KICAD_SHARE=${n3_root_share}"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "COPPERLINE_TEST_CLEANUP_SWAP_ROOT=${n3_root_aside}"
  "${FAULT_CLI}" roundtrip "${base}/n3-root-swap-src"
  --copy "${base}/copy-n3-root-swap" --convert)
cp_expect_error("${res_n3r}" "${out_n3r}" "1" "io_error" "cleanup_failed"
  "N3 staging root replacement")
cp_assert_empty_stderr("${err_n3r}" "N3 staging root replacement")
if(NOT IS_DIRECTORY "${base}/copy-n3-root-swap.copperline-stage")
  message(FATAL_ERROR "N3 staging root replacement removed the replacement directory")
endif()
file(READ "${base}/copy-n3-root-swap.copperline-stage/keep.txt" n3_root_keep)
cp_assert_eq("${n3_root_keep}" "keep\n" "N3 staging root replacement content")
cp_snapshot("${base}/n3-root-swap-src" n3_root_swap_after)
cp_assert_unchanged("${n3_root_swap_before}" "${n3_root_swap_after}"
  "N3 staging root replacement source preservation")
file(REMOVE_RECURSE "${base}/copy-n3-root-swap.copperline-stage")
file(REMOVE_RECURSE "${n3_root_aside}")

# K2: verified toolchain-only patch with unchanged formats and libraries.
# No schematic or library bytes change; the copy records the exact build.
cp_prepare_roundtrip_project("${base}/k2-patch")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/k2-patch/copperline-toolchain.json")
cp_snapshot("${base}/k2-patch" k2_patch_before)
cp_run_stub("${base}/stub-ubuntu" "${base}/empty" "${base}/cwd" out_k2 err_k2 res_k2
  roundtrip "${base}/k2-patch" --copy "${base}/copy-k2-patch" --toolchain-only)
cp_assert_eq("${res_k2}" "0" "K2 patch exit (${err_k2})")
cp_assert_empty_stderr("${err_k2}" "K2 patch")
cp_json_assert_eq("${out_k2}" "copperline.roundtrip.v1" "K2 schema" "schema")
cp_json_assert_on("${out_k2}" "K2 ok" "ok")
cp_json_assert_eq("${out_k2}" "roundtrip" "K2 operation" "operation")
cp_json_assert_eq("${out_k2}" "toolchain_only" "K2 mode" "mode")
cp_json_assert_type("${out_k2}" "NULL" "K2 edit null" "edit")
cp_json_assert_eq("${out_k2}" "kicad-10" "K2 target profile"
  "compatibility" "target_profile")
cp_json_assert_eq("${out_k2}" "10.0.8+${ubuntu}" "K2 selected build"
  "compatibility" "selected_build")
cp_json_assert_eq("${out_k2}" "10.0.8+${official}" "K2 recorded build"
  "compatibility" "recorded_build")
cp_json_assert_on("${out_k2}" "K2 formats unchanged"
  "compatibility" "formats_unchanged")
cp_json_assert_on("${out_k2}" "K2 libraries unchanged"
  "compatibility" "libraries_unchanged")
cp_json_assert_off("${out_k2}" "K2 format change" "compatibility" "format_change")
cp_json_assert_on("${out_k2}" "K2 verified patch" "compatibility" "patch")
cp_json_assert_off("${out_k2}" "K2 conversion required"
  "conversion" "required")
cp_json_assert_off("${out_k2}" "K2 conversion performed"
  "conversion" "performed")
cp_json_assert_on("${out_k2}" "K2 semantic identity"
  "conversion" "semantic_identity_preserved")
cp_json_length("${out_k2}" k2_changed_len "changed_files")
cp_assert_eq("${k2_changed_len}" "1" "K2 changed files length")
cp_json_assert_eq("${out_k2}" "copperline-toolchain.json" "K2 changed file"
  "changed_files" 0)
cp_json_assert_eq("${out_k2}" "8" "K2 copy file count" "copy" "file_count")
cp_json_assert_eq("${out_k2}" "${official}" "K2 recorded report commit"
  "toolchain" "recorded" "build" "commit")
cp_json_assert_eq("${out_k2}" "${ubuntu}" "K2 selected report commit"
  "toolchain" "selected" "commit")
cp_json_assert_eq("${out_k2}" "machine_setting" "K2 selection reason"
  "toolchain" "selection_reason")
cp_snapshot("${base}/k2-patch" k2_patch_after)
cp_assert_unchanged("${k2_patch_before}" "${k2_patch_after}"
  "K2 patch source preservation")
cp_assert_published("${base}/copy-k2-patch" "K2 patch")
foreach(rel IN LISTS fixture_files)
  cp_assert_file_equal("${base}/k2-patch/${rel}"
    "${base}/copy-k2-patch/${rel}" "K2 patch byte identity ${rel}")
endforeach()
file(READ "${base}/copy-k2-patch/copperline-toolchain.json" k2_profile)
cp_json_assert_eq("${k2_profile}" "copperline.toolchain.v1" "K2 profile schema"
  "schema")
cp_json_assert_eq("${k2_profile}" "kicad" "K2 profile adapter" "adapter")
cp_json_assert_eq("${k2_profile}" "kicad-10" "K2 profile id" "profile_id")
cp_json_assert_eq("${k2_profile}" "10.0.8" "K2 profile version"
  "build" "version")
cp_json_assert_eq("${k2_profile}" "${ubuntu}" "K2 profile commit"
  "build" "commit")
cp_json_assert_eq("${k2_profile}" "fnv1a64:017782bc0b8fe57c"
  "K2 profile symbols fingerprint" "libraries" "symbols" "fingerprint")
cp_json_assert_eq("${k2_profile}" "fnv1a64:ac4e8c6b11d70a54"
  "K2 profile footprints fingerprint" "libraries" "footprints" "fingerprint")
cp_assert_absent("${base}/copy-k2-patch/roundtrip-mini.kicad_prl" "K2 no prl")

# K2 control: first recording without a recorded profile also rewrites nothing.
cp_prepare_roundtrip_project("${base}/k2-initial")
cp_snapshot("${base}/k2-initial" k2_initial_before)
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_k2i   err_k2i res_k2i roundtrip "${base}/k2-initial" --copy "${base}/copy-k2-initial"   --toolchain-only)
cp_assert_eq("${res_k2i}" "0" "K2 initial exit (${err_k2i})")
cp_assert_empty_stderr("${err_k2i}" "K2 initial")
cp_json_assert_eq("${out_k2i}" "toolchain_only" "K2 initial mode" "mode")
cp_json_assert_off("${out_k2i}" "K2 initial patch" "compatibility" "patch")
cp_json_assert_type("${out_k2i}" "NULL" "K2 initial recorded build"
  "compatibility" "recorded_build")
cp_json_assert_on("${out_k2i}" "K2 initial formats unchanged"
  "compatibility" "formats_unchanged")
cp_json_assert_on("${out_k2i}" "K2 initial libraries unchanged"
  "compatibility" "libraries_unchanged")
cp_json_length("${out_k2i}" k2i_changed_len "changed_files")
cp_assert_eq("${k2i_changed_len}" "1" "K2 initial changed files length")
cp_json_assert_eq("${out_k2i}" "copperline-toolchain.json" "K2 initial changed"
  "changed_files" 0)
cp_json_assert_eq("${out_k2i}" "8" "K2 initial copy file count"
  "copy" "file_count")
cp_snapshot("${base}/k2-initial" k2_initial_after)
cp_assert_unchanged("${k2_initial_before}" "${k2_initial_after}"
  "K2 initial source preservation")
foreach(rel IN LISTS fixture_files)
  cp_assert_file_equal("${base}/k2-initial/${rel}"
    "${base}/copy-k2-initial/${rel}" "K2 initial byte identity ${rel}")
endforeach()
file(READ "${base}/copy-k2-initial/copperline-toolchain.json" k2i_profile)
cp_json_assert_eq("${k2i_profile}" "${official}" "K2 initial profile commit"
  "build" "commit")

# K2 refusal: library fingerprint change is not a toolchain-only patch.
cp_prepare_roundtrip_project("${base}/k2-badlib")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/k2-badlib/copperline-toolchain.json")
file(READ "${base}/k2-badlib/copperline-toolchain.json" badlib_profile)
string(REPLACE "017782bc0b8fe57c" "0000000000000000" badlib_profile
  "${badlib_profile}")
file(WRITE "${base}/k2-badlib/copperline-toolchain.json" "${badlib_profile}")
cp_snapshot("${base}/k2-badlib" k2_badlib_before)
cp_run_stub("${base}/stub-ubuntu" "${base}/empty" "${base}/cwd" out_k2b err_k2b   res_k2b roundtrip "${base}/k2-badlib" --copy "${base}/copy-k2-badlib"   --toolchain-only)
cp_expect_error("${res_k2b}" "${out_k2b}" "7" "environment" "library_mismatch"
  "K2 library mismatch")
cp_assert_empty_stderr("${err_k2b}" "K2 library mismatch")
cp_assert_no_partial_output("${base}/copy-k2-badlib" "K2 library mismatch")
cp_snapshot("${base}/k2-badlib" k2_badlib_after)
cp_assert_unchanged("${k2_badlib_before}" "${k2_badlib_after}"
  "K2 library mismatch source preservation")

# K2 refusal: a recorded release version change is not a verified patch.
cp_prepare_roundtrip_project("${base}/k2-version")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/k2-version/copperline-toolchain.json")
file(READ "${base}/k2-version/copperline-toolchain.json" version_profile)
string(REPLACE "\"10.0.8\"" "\"10.0.7\"" version_profile "${version_profile}")
file(WRITE "${base}/k2-version/copperline-toolchain.json" "${version_profile}")
cp_snapshot("${base}/k2-version" k2_version_before)
cp_run_stub("${base}/stub-ubuntu" "${base}/empty" "${base}/cwd" out_k2v err_k2v   res_k2v roundtrip "${base}/k2-version" --copy "${base}/copy-k2-version"   --toolchain-only)
cp_expect_error("${res_k2v}" "${out_k2v}" "4" "unsupported_scope"
  "not_toolchain_patch" "K2 version change")
cp_assert_empty_stderr("${err_k2v}" "K2 version change")
cp_assert_no_partial_output("${base}/copy-k2-version" "K2 version change")
cp_snapshot("${base}/k2-version" k2_version_after)
cp_assert_unchanged("${k2_version_before}" "${k2_version_after}"
  "K2 version change source preservation")

# K3 separation: current-format projects do not need conversion; older
# formats require --convert instead of the no-rewrite modes.
cp_prepare_roundtrip_project("${base}/k3-current")
cp_snapshot("${base}/k3-current" k3_current_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_k3c err_k3c   res_k3c roundtrip "${base}/k3-current" --copy "${base}/copy-k3-current"   --convert)
cp_expect_error("${res_k3c}" "${out_k3c}" "4" "unsupported_scope"
  "conversion_not_required" "K3 conversion not required")
cp_assert_empty_stderr("${err_k3c}" "K3 conversion not required")
cp_assert_no_partial_output("${base}/copy-k3-current" "K3 conversion not required")
cp_snapshot("${base}/k3-current" k3_current_after)
cp_assert_unchanged("${k3_current_before}" "${k3_current_after}"
  "K3 current source preservation")

cp_make_old_project("${base}/k3-old")
cp_snapshot("${base}/k3-old" k3_old_before)
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_rt_old   err_rt_old res_rt_old roundtrip "${base}/k3-old"   --copy "${base}/copy-rt-old")
cp_expect_error("${res_rt_old}" "${out_rt_old}" "4" "unsupported_format"
  "format_conversion_required" "round trip older format")
cp_assert_no_partial_output("${base}/copy-rt-old" "round trip older format")
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_k2_old   err_k2_old res_k2_old roundtrip "${base}/k3-old"   --copy "${base}/copy-k2-old" --toolchain-only)
cp_expect_error("${res_k2_old}" "${out_k2_old}" "4" "unsupported_format"
  "format_conversion_required" "toolchain-only older format")
cp_assert_no_partial_output("${base}/copy-k2-old" "toolchain-only older format")
cp_snapshot("${base}/k3-old" k3_old_after)
cp_assert_unchanged("${k3_old_before}" "${k3_old_after}"
  "older format refusal preservation")

# K3: conversion copies the complete hierarchy, settings, rules, local
# libraries and tables to a separate directory and uses the profile formats.
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_conv err_conv   res_conv roundtrip "${base}/k3-old" --copy "${base}/converted" --convert)
cp_assert_eq("${res_conv}" "0" "K3 conversion exit (${err_conv})")
cp_assert_empty_stderr("${err_conv}" "K3 conversion")
cp_json_assert_eq("${out_conv}" "copperline.roundtrip.v1" "K3 schema" "schema")
cp_json_assert_on("${out_conv}" "K3 ok" "ok")
cp_json_assert_eq("${out_conv}" "roundtrip" "K3 operation" "operation")
cp_json_assert_eq("${out_conv}" "format_conversion" "K3 mode" "mode")
cp_json_assert_type("${out_conv}" "NULL" "K3 edit null" "edit")
cp_json_assert_eq("${out_conv}" "20260306" "K3 target format schematic"
  "formats" "schematic")
cp_json_assert_eq("${out_conv}" "20251024" "K3 target format symbol"
  "formats" "symbol")
cp_json_assert_eq("${out_conv}" "20260206" "K3 target format footprint"
  "formats" "footprint")
cp_json_assert_eq("${out_conv}" "7" "K3 target format table"
  "formats" "library_table")
cp_json_assert_eq("${out_conv}" "kicad-10" "K3 target profile"
  "compatibility" "target_profile")
cp_json_assert_eq("${out_conv}" "10.0.8+${official}" "K3 selected build"
  "compatibility" "selected_build")
cp_json_assert_type("${out_conv}" "NULL" "K3 recorded build"
  "compatibility" "recorded_build")
cp_json_assert_on("${out_conv}" "K3 format change" "compatibility" "format_change")
cp_json_assert_off("${out_conv}" "K3 formats unchanged"
  "compatibility" "formats_unchanged")
cp_json_assert_on("${out_conv}" "K3 libraries unchanged"
  "compatibility" "libraries_unchanged")
cp_json_assert_off("${out_conv}" "K3 patch" "compatibility" "patch")
cp_json_assert_on("${out_conv}" "K3 conversion required"
  "conversion" "required")
cp_json_assert_on("${out_conv}" "K3 conversion performed"
  "conversion" "performed")
cp_json_assert_on("${out_conv}" "K3 semantic identity"
  "conversion" "semantic_identity_preserved")
cp_json_assert_eq("${out_conv}" "20260306" "K3 target schematic format"
  "conversion" "target_schematic_format")
cp_json_length("${out_conv}" conv_source_formats "conversion" "source_schematic_formats")
cp_assert_eq("${conv_source_formats}" "1" "K3 source formats length")
cp_json_assert_eq("${out_conv}" "20231120" "K3 source format"
  "conversion" "source_schematic_formats" 0)
cp_json_length("${out_conv}" conv_sheet_len "conversion" "converted_sheets")
cp_assert_eq("${conv_sheet_len}" "3" "K3 converted sheets length")
cp_json_assert_eq("${out_conv}" "roundtrip-mini.kicad_sch" "K3 converted root"
  "conversion" "converted_sheets" 0)
cp_json_assert_eq("${out_conv}" "power.kicad_sch" "K3 converted power"
  "conversion" "converted_sheets" 1)
cp_json_assert_eq("${out_conv}" "nested/leaf.kicad_sch" "K3 converted leaf"
  "conversion" "converted_sheets" 2)
cp_json_length("${out_conv}" conv_changed_len "changed_files")
cp_assert_eq("${conv_changed_len}" "3" "K3 changed files length")
cp_json_assert_eq("${out_conv}" "nested/leaf.kicad_sch" "K3 changed 0"
  "changed_files" 0)
cp_json_assert_eq("${out_conv}" "power.kicad_sch" "K3 changed 1"
  "changed_files" 1)
cp_json_assert_eq("${out_conv}" "roundtrip-mini.kicad_sch" "K3 changed 2"
  "changed_files" 2)
cp_json_assert_eq("${out_conv}" "7" "K3 copy file count" "copy" "file_count")
cp_snapshot("${base}/k3-old" k3_after)
cp_assert_unchanged("${k3_old_before}" "${k3_after}" "K3 original preservation")
cp_assert_published("${base}/converted" "K3 conversion")
foreach(rel roundtrip-mini.kicad_pro roundtrip-local.kicad_sym
  sym-lib-table roundtrip-mini.kicad_dru)
  cp_assert_file_equal("${base}/k3-old/${rel}" "${base}/converted/${rel}"
    "K3 preserved non-sheet ${rel}")
endforeach()
foreach(sheet IN LISTS sheet_files)
  if(NOT EXISTS "${base}/converted/${sheet}")
    message(FATAL_ERROR "K3 converted sheet is missing: ${sheet}")
  endif()
  file(READ "${base}/converted/${sheet}" converted_sheet)
  string(FIND "${converted_sheet}" "(version 20260306)" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "K3 converted sheet lacks profile format: ${sheet}")
  endif()
endforeach()
cp_assert_absent("${base}/converted/roundtrip-mini.kicad_prl" "K3 no prl")
file(READ "${base}/converted/roundtrip-local.kicad_sym" k3_local_lib)
string(FIND "${k3_local_lib}" "(version 20251024)" k3_lib_pos)
if(k3_lib_pos EQUAL -1)
  message(FATAL_ERROR "K3 converted copy must keep the profile symbol format identifier")
endif()
file(READ "${base}/converted/sym-lib-table" k3_table)
string(FIND "${k3_table}" "(version 7)" k3_table_pos)
if(k3_table_pos EQUAL -1)
  message(FATAL_ERROR "K3 converted copy must keep the profile table format identifier")
endif()

cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_ci   err_ci res_ci inspect "${base}/converted" --part R2)
cp_assert_eq("${res_ci}" "0" "K3 inspect converted exit (${err_ci})")
cp_json_assert_on("${out_ci}" "K3 inspect converted ok" "ok")
cp_json_assert_eq("${out_ci}" "20260306" "K3 inspect format"
  "project" "schematic_format")
cp_json_length("${out_ci}" k3_sheet_count "sheets")
cp_assert_eq("${k3_sheet_count}" "3" "K3 converted sheet count")
foreach(i RANGE 0 2)
  cp_json_assert_eq("${out_ci}" "20260306" "K3 converted sheet format ${i}"
    "sheets" ${i} "format_version")
endforeach()
cp_json_assert_eq("${out_ci}" "R2" "K3 inspect R2" "selection" "reference")
cp_json_assert_eq("${out_ci}" "4k7" "K3 inspect R2 value" "selection" "value")
cp_json_assert_eq("${out_ci}" "dddddddd-dddd-4ddd-8ddd-dddddddddddd"
  "K3 inspect R2 uuid" "selection" "uuid")
cp_json_assert_eq("${out_ci}" "power.kicad_sch" "K3 inspect R2 sheet"
  "selection" "sheet_file")

cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_citp   err_citp res_citp inspect "${base}/converted" --part TP1)
cp_assert_eq("${res_citp}" "0" "K3 inspect TP1 exit (${err_citp})")
cp_json_assert_eq("${out_citp}" "TestPoint" "K3 inspect TP1 value"
  "selection" "value")
cp_json_assert_eq("${out_citp}" "RoundtripLocal:TP" "K3 inspect TP1 library"
  "selection" "library_id")
cp_json_assert_eq("${out_citp}" "66666666-6666-4666-8666-666666666666"
  "K3 inspect TP1 uuid" "selection" "uuid")
cp_json_assert_eq("${out_citp}" "nested/leaf.kicad_sch" "K3 inspect TP1 sheet"
  "selection" "sheet_file")

# N1: local state and recorded profile keep the actual on-disk spelling and
# bytes on case-insensitive hosts.
if(WIN32 OR APPLE)
  cp_make_old_project("${base}/n1-prl-mixed")
  file(WRITE "${base}/n1-prl-mixed/Roundtrip-Mini.kicad_prl" "(mixed state)\n")
  cp_snapshot("${base}/n1-prl-mixed" n1_prl_mixed_before)
  cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_n1p err_n1p res_n1p
    roundtrip "${base}/n1-prl-mixed" --copy "${base}/copy-n1-prl-mixed" --convert)
  cp_assert_eq("${res_n1p}" "0" "N1 mixed-case prl conversion exit (${err_n1p})")
  cp_assert_empty_stderr("${err_n1p}" "N1 mixed-case prl conversion")
  cp_json_assert_on("${out_n1p}" "N1 mixed-case prl ok" "ok")
  cp_json_assert_eq("${out_n1p}" "8" "N1 mixed-case prl file count"
    "copy" "file_count")
  cp_json_length("${out_n1p}" n1_prl_changed "changed_files")
  cp_assert_eq("${n1_prl_changed}" "3" "N1 mixed-case prl changed length")
  cp_assert_published("${base}/copy-n1-prl-mixed" "N1 mixed-case prl")
  cp_assert_file_equal(
    "${base}/n1-prl-mixed/Roundtrip-Mini.kicad_prl"
    "${base}/copy-n1-prl-mixed/Roundtrip-Mini.kicad_prl"
    "N1 mixed-case prl spelling and bytes")
  file(GLOB n1_prl_entries RELATIVE "${base}/copy-n1-prl-mixed"
    "${base}/copy-n1-prl-mixed/*.kicad_prl")
  cp_assert_eq("${n1_prl_entries}" "Roundtrip-Mini.kicad_prl"
    "N1 mixed-case prl published spelling")
  cp_snapshot("${base}/n1-prl-mixed" n1_prl_mixed_after)
  cp_assert_unchanged("${n1_prl_mixed_before}" "${n1_prl_mixed_after}"
    "N1 mixed-case prl source preservation")

  cp_prepare_roundtrip_project("${base}/n1-profile-mixed")
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${base}/n1-profile-mixed/Copperline-Toolchain.json")
  cp_snapshot("${base}/n1-profile-mixed" n1_profile_mixed_before)
  cp_run_stub("${base}/stub-ubuntu" "${base}/empty" "${base}/cwd"
    out_n1f err_n1f res_n1f
    roundtrip "${base}/n1-profile-mixed"
    --copy "${base}/copy-n1-profile-mixed" --toolchain-only)
  cp_assert_eq("${res_n1f}" "0" "N1 mixed-case profile exit (${err_n1f})")
  cp_assert_empty_stderr("${err_n1f}" "N1 mixed-case profile")
  cp_json_assert_on("${out_n1f}" "N1 mixed-case profile ok" "ok")
  cp_json_assert_eq("${out_n1f}" "toolchain_only" "N1 mixed-case profile mode"
    "mode")
  cp_json_length("${out_n1f}" n1_profile_changed "changed_files")
  cp_assert_eq("${n1_profile_changed}" "1"
    "N1 mixed-case profile changed length")
  cp_json_assert_eq("${out_n1f}" "Copperline-Toolchain.json"
    "N1 mixed-case profile changed file" "changed_files" 0)
  cp_json_assert_eq("${out_n1f}" "8" "N1 mixed-case profile file count"
    "copy" "file_count")
  cp_assert_published("${base}/copy-n1-profile-mixed" "N1 mixed-case profile")
  file(READ "${base}/copy-n1-profile-mixed/Copperline-Toolchain.json"
    n1_profile_written)
  cp_json_assert_eq("${n1_profile_written}" "${ubuntu}"
    "N1 mixed-case profile selected commit" "build" "commit")
  file(GLOB n1_profile_entries RELATIVE "${base}/copy-n1-profile-mixed"
    "${base}/copy-n1-profile-mixed/*.json")
  cp_assert_eq("${n1_profile_entries}" "Copperline-Toolchain.json"
    "N1 mixed-case profile published spelling")
  cp_snapshot("${base}/n1-profile-mixed" n1_profile_mixed_after)
  cp_assert_unchanged("${n1_profile_mixed_before}" "${n1_profile_mixed_after}"
    "N1 mixed-case profile source preservation")
endif()

if(UNIX AND NOT APPLE)
  cp_make_old_project("${base}/n1-prl-distinct")
  file(WRITE "${base}/n1-prl-distinct/roundtrip-mini.kicad_prl" "(lower state)\n")
  file(WRITE "${base}/n1-prl-distinct/Roundtrip-Mini.kicad_prl" "(upper state)\n")
  cp_snapshot("${base}/n1-prl-distinct" n1_prl_distinct_before)
  cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_n1d err_n1d res_n1d
    roundtrip "${base}/n1-prl-distinct" --copy "${base}/copy-n1-prl-distinct" --convert)
  cp_assert_eq("${res_n1d}" "0" "N1 distinct prl conversion exit (${err_n1d})")
  cp_assert_empty_stderr("${err_n1d}" "N1 distinct prl conversion")
  cp_json_assert_eq("${out_n1d}" "9" "N1 distinct prl file count"
    "copy" "file_count")
  cp_assert_published("${base}/copy-n1-prl-distinct" "N1 distinct prl")
  foreach(rel roundtrip-mini.kicad_prl Roundtrip-Mini.kicad_prl)
    cp_assert_file_equal("${base}/n1-prl-distinct/${rel}"
      "${base}/copy-n1-prl-distinct/${rel}" "N1 distinct prl bytes ${rel}")
  endforeach()
  cp_snapshot("${base}/n1-prl-distinct" n1_prl_distinct_after)
  cp_assert_unchanged("${n1_prl_distinct_before}" "${n1_prl_distinct_after}"
    "N1 distinct prl source preservation")

  cp_prepare_roundtrip_project("${base}/n1-profile-distinct")
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${base}/n1-profile-distinct/Copperline-Toolchain.json")
  cp_snapshot("${base}/n1-profile-distinct" n1_profile_distinct_before)
  cp_run_stub("${base}/stub-ubuntu" "${base}/empty" "${base}/cwd"
    out_n1fd err_n1fd res_n1fd
    roundtrip "${base}/n1-profile-distinct"
    --copy "${base}/copy-n1-profile-distinct" --toolchain-only)
  cp_assert_eq("${res_n1fd}" "0" "N1 distinct profile exit (${err_n1fd})")
  cp_assert_empty_stderr("${err_n1fd}" "N1 distinct profile")
  cp_json_assert_eq("${out_n1fd}" "9" "N1 distinct profile file count"
    "copy" "file_count")
  cp_json_length("${out_n1fd}" n1_profile_distinct_changed "changed_files")
  cp_assert_eq("${n1_profile_distinct_changed}" "1"
    "N1 distinct profile changed length")
  cp_json_assert_eq("${out_n1fd}" "copperline-toolchain.json"
    "N1 distinct profile changed file" "changed_files" 0)
  cp_assert_published("${base}/copy-n1-profile-distinct"
    "N1 distinct profile")
  cp_assert_file_equal(
    "${base}/n1-profile-distinct/Copperline-Toolchain.json"
    "${base}/copy-n1-profile-distinct/Copperline-Toolchain.json"
    "N1 distinct mixed-case profile preserved")
  file(READ "${base}/copy-n1-profile-distinct/copperline-toolchain.json"
    n1_profile_distinct_written)
  cp_json_assert_eq("${n1_profile_distinct_written}" "${ubuntu}"
    "N1 distinct lowercase profile selected commit" "build" "commit")
  cp_snapshot("${base}/n1-profile-distinct" n1_profile_distinct_after)
  cp_assert_unchanged("${n1_profile_distinct_before}"
    "${n1_profile_distinct_after}" "N1 distinct profile source preservation")
endif()

# K3 validates actual project-local library and table format identifiers.
cp_make_old_project("${base}/k3-old-lib")
file(READ "${base}/k3-old-lib/roundtrip-local.kicad_sym" old_lib)
string(REPLACE "(version 20251024)" "(version 20231120)" old_lib "${old_lib}")
file(WRITE "${base}/k3-old-lib/roundtrip-local.kicad_sym" "${old_lib}")
string(REPLACE "(version 20231120)" "(version 20241209)" second_lib "${old_lib}")
file(MAKE_DIRECTORY "${base}/k3-old-lib/lib")
file(WRITE "${base}/k3-old-lib/lib/second.kicad_sym" "${second_lib}")
cp_snapshot("${base}/k3-old-lib" k3_old_lib_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_old_lib err_old_lib res_old_lib
  roundtrip "${base}/k3-old-lib" --copy "${base}/copy-k3-old-lib" --convert)
cp_assert_eq("${res_old_lib}" "0" "old local symbol format exit (${out_old_lib})")
cp_assert_empty_stderr("${err_old_lib}" "old local symbol format")
cp_json_length("${out_old_lib}" old_lib_count "conversion" "converted_libraries")
cp_assert_eq("${old_lib_count}" "2" "old local symbol format library count")
cp_json_length("${out_old_lib}" old_lib_formats "conversion" "source_symbol_formats")
cp_assert_eq("${old_lib_formats}" "2" "old local symbol format source formats")
cp_json_assert_eq("${out_old_lib}" "20251024" "old local symbol format target"
  "conversion" "target_symbol_format")
cp_json_assert_eq("${out_old_lib}" "20251024" "old local symbol format of the copy"
  "formats" "symbol")
cp_json_length("${out_old_lib}" old_lib_changed "changed_files")
cp_assert_eq("${old_lib_changed}" "5" "old local symbol format changed files")
string(REPLACE "(version 20231120)" "(version 20251024)" new_lib "${old_lib}")
foreach(rel roundtrip-local.kicad_sym lib/second.kicad_sym)
  file(READ "${base}/copy-k3-old-lib/${rel}" converted_lib)
  cp_assert_eq("${converted_lib}" "${new_lib}" "converted bytes of ${rel}")
endforeach()
cp_snapshot("${base}/k3-old-lib" k3_old_lib_after)
cp_assert_unchanged("${k3_old_lib_before}" "${k3_old_lib_after}"
  "old local symbol format source preservation")

# Only the library is older. The sheets and all other files stay.
cp_prepare_roundtrip_project("${base}/k3-lib-only")
file(WRITE "${base}/k3-lib-only/roundtrip-local.kicad_sym" "${old_lib}")
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_lib_only err_lib_only res_lib_only
  roundtrip "${base}/k3-lib-only" --copy "${base}/copy-k3-lib-only" --convert)
cp_assert_eq("${res_lib_only}" "0" "old library only exit (${out_lib_only})")
cp_json_length("${out_lib_only}" lib_only_changed "changed_files")
cp_assert_eq("${lib_only_changed}" "1" "old library only changed files")
cp_json_assert_eq("${out_lib_only}" "roundtrip-local.kicad_sym"
  "old library only changed file" "changed_files" 0)

# KiCad changed a pin number, or did not convert the library.
foreach(mode corrupt noop)
  file(COPY "${base}/upgrade/" DESTINATION "${base}/upgrade-library-${mode}")
endforeach()
file(WRITE "${base}/upgrade-library-corrupt/bin/stub-upgrade-corrupt-library" "corrupt\n")
file(WRITE "${base}/upgrade-library-noop/bin/stub-upgrade-noop" "noop\n")
foreach(row "corrupt;conversion_mismatch" "noop;conversion_incomplete")
  list(GET row 0 mode)
  list(GET row 1 reason)
  cp_run_stub("${base}/upgrade-library-${mode}" "${base}/empty" "${base}/cwd"
    out_lib_bad err_lib_bad res_lib_bad
    roundtrip "${base}/k3-lib-only" --copy "${base}/copy-k3-lib-${mode}" --convert)
  cp_expect_error("${res_lib_bad}" "${out_lib_bad}" "5" "external_tool_failure"
    "${reason}" "library conversion ${mode}")
  string(FIND "${out_lib_bad}" "roundtrip-local.kicad_sym" named)
  if(named EQUAL -1)
    message(FATAL_ERROR "library conversion ${mode} names no library: ${out_lib_bad}")
  endif()
  cp_assert_no_partial_output("${base}/copy-k3-lib-${mode}" "library conversion ${mode}")
endforeach()

# One library more than the budget.
cp_prepare_roundtrip_project("${base}/k3-many-libs")
foreach(number RANGE 1 17)
  file(WRITE "${base}/k3-many-libs/old-${number}.kicad_sym" "${old_lib}")
endforeach()
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_many err_many res_many
  roundtrip "${base}/k3-many-libs" --copy "${base}/copy-k3-many-libs" --convert)
cp_expect_error("${res_many}" "${out_many}" "2" "invalid_input"
  "limit_exceeded" "too many old local libraries")
file(REMOVE "${base}/k3-many-libs/old-17.kicad_sym")
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_many err_many res_many
  roundtrip "${base}/k3-many-libs" --copy "${base}/copy-k3-many-libs" --convert)
cp_assert_eq("${res_many}" "0" "sixteen old local libraries (${out_many})")

# A library of a newer KiCad stays refused.
cp_make_old_project("${base}/k3-new-lib")
string(REPLACE "(version 20231120)" "(version 20991231)" future_lib "${old_lib}")
file(WRITE "${base}/k3-new-lib/roundtrip-local.kicad_sym" "${future_lib}")
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_new_lib err_new_lib res_new_lib
  roundtrip "${base}/k3-new-lib" --copy "${base}/copy-k3-new-lib" --convert)
cp_expect_error("${res_new_lib}" "${out_new_lib}" "4" "unsupported_format"
  "unsupported_format" "newer local symbol format")
cp_assert_no_partial_output("${base}/copy-k3-new-lib" "newer local symbol format")

cp_make_old_project("${base}/k3-old-table")
file(READ "${base}/k3-old-table/sym-lib-table" old_table)
string(REPLACE "(version 7)" "(version 5)" old_table "${old_table}")
file(WRITE "${base}/k3-old-table/sym-lib-table" "${old_table}")
cp_snapshot("${base}/k3-old-table" k3_old_table_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_old_table err_old_table res_old_table
  roundtrip "${base}/k3-old-table" --copy "${base}/copy-k3-old-table" --convert)
cp_expect_error("${res_old_table}" "${out_old_table}" "4" "unsupported_format"
  "unsupported_format" "old local library table format")
cp_assert_no_partial_output("${base}/copy-k3-old-table" "old local library table format")
cp_snapshot("${base}/k3-old-table" k3_old_table_after)
cp_assert_unchanged("${k3_old_table_before}" "${k3_old_table_after}"
  "old local library table format source preservation")

cp_make_old_project("${base}/k3-old-footprint")
file(MAKE_DIRECTORY "${base}/k3-old-footprint/local.pretty")
file(WRITE "${base}/k3-old-footprint/local.pretty/R.kicad_mod"
  "(footprint \"R\" (version 20231120) (generator \"pcbnew\"))\n")
cp_snapshot("${base}/k3-old-footprint" k3_old_fp_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_old_fp err_old_fp res_old_fp
  roundtrip "${base}/k3-old-footprint" --copy "${base}/copy-k3-old-footprint" --convert)
cp_expect_error("${res_old_fp}" "${out_old_fp}" "4" "unsupported_format"
  "unsupported_format" "old local footprint format")
cp_assert_no_partial_output("${base}/copy-k3-old-footprint" "old local footprint format")
cp_snapshot("${base}/k3-old-footprint" k3_old_fp_after)
cp_assert_unchanged("${k3_old_fp_before}" "${k3_old_fp_after}"
  "old local footprint format source preservation")

cp_make_old_project("${base}/k3-old-fp-table")
file(WRITE "${base}/k3-old-fp-table/fp-lib-table"
  "(fp_lib_table (version 5) (lib (name \"Local\") (type \"KiCad\") (uri \"local.pretty\")))\n")
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_old_fpt err_old_fpt res_old_fpt
  roundtrip "${base}/k3-old-fp-table" --copy "${base}/copy-k3-old-fp-table" --convert)
cp_expect_error("${res_old_fpt}" "${out_old_fpt}" "4" "unsupported_format"
  "unsupported_format" "old local footprint table format")
cp_assert_no_partial_output("${base}/copy-k3-old-fp-table" "old local footprint table format")

cp_make_old_project("${base}/k3-malformed-lib")
file(WRITE "${base}/k3-malformed-lib/roundtrip-local.kicad_sym"
  "(kicad_symbol_lib (version 20251024) (symbol \"TP\"\n")
cp_snapshot("${base}/k3-malformed-lib" k3_bad_lib_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_bad_lib err_bad_lib res_bad_lib
  roundtrip "${base}/k3-malformed-lib" --copy "${base}/copy-k3-malformed-lib" --convert)
cp_expect_error("${res_bad_lib}" "${out_bad_lib}" "2" "invalid_input"
  "malformed_library" "malformed local symbol library")
cp_assert_no_partial_output("${base}/copy-k3-malformed-lib" "malformed local symbol library")
cp_snapshot("${base}/k3-malformed-lib" k3_bad_lib_after)
cp_assert_unchanged("${k3_bad_lib_before}" "${k3_bad_lib_after}"
  "malformed local symbol library source preservation")

cp_make_old_project("${base}/k3-malformed-table")
file(WRITE "${base}/k3-malformed-table/sym-lib-table" "(sym_lib_table (version 7)\n")
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_bad_table err_bad_table res_bad_table
  roundtrip "${base}/k3-malformed-table" --copy "${base}/copy-k3-malformed-table" --convert)
cp_expect_error("${res_bad_table}" "${out_bad_table}" "2" "invalid_input"
  "malformed_library" "malformed local library table")
cp_assert_no_partial_output("${base}/copy-k3-malformed-table" "malformed local library table")

# Valid local footprint and tables keep byte identity and report actual formats.
cp_make_old_project("${base}/k3-local-control")
file(MAKE_DIRECTORY "${base}/k3-local-control/local.pretty")
file(WRITE "${base}/k3-local-control/local.pretty/R.kicad_mod"
  "(footprint \"R\" (version 20260206) (generator \"pcbnew\"))\n")
file(WRITE "${base}/k3-local-control/fp-lib-table"
  "(fp_lib_table (version 7) (lib (name \"Local\") (type \"KiCad\") (uri \"local.pretty\")))\n")
cp_snapshot("${base}/k3-local-control" k3_local_control_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_local_control err_local_control res_local_control
  roundtrip "${base}/k3-local-control" --copy "${base}/copy-k3-local-control" --convert)
cp_assert_eq("${res_local_control}" "0" "K3 local format control exit (${err_local_control})")
cp_json_assert_on("${out_local_control}" "K3 local format control ok" "ok")
cp_json_assert_eq("${out_local_control}" "20251024" "K3 local format symbol reported"
  "formats" "symbol")
cp_json_assert_eq("${out_local_control}" "20260206" "K3 local format footprint reported"
  "formats" "footprint")
cp_json_assert_eq("${out_local_control}" "7" "K3 local format table reported"
  "formats" "library_table")
cp_assert_published("${base}/copy-k3-local-control" "K3 local format control")
foreach(rel roundtrip-local.kicad_sym sym-lib-table fp-lib-table
  local.pretty/R.kicad_mod roundtrip-mini.kicad_pro roundtrip-mini.kicad_dru)
  cp_assert_file_equal("${base}/k3-local-control/${rel}"
    "${base}/copy-k3-local-control/${rel}" "K3 local format preserved ${rel}")
endforeach()
cp_snapshot("${base}/k3-local-control" k3_local_control_after)
cp_assert_unchanged("${k3_local_control_before}" "${k3_local_control_after}"
  "K3 local format control source preservation")

cp_prepare_roundtrip_project("${base}/rt-old-lib")
file(READ "${base}/rt-old-lib/roundtrip-local.kicad_sym" rt_lib)
string(REPLACE "(version 20251024)" "(version 20231120)" rt_lib "${rt_lib}")
file(WRITE "${base}/rt-old-lib/roundtrip-local.kicad_sym" "${rt_lib}")
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_rt_lib err_rt_lib res_rt_lib
  roundtrip "${base}/rt-old-lib" --copy "${base}/copy-rt-old-lib")
cp_expect_error("${res_rt_lib}" "${out_rt_lib}" "4" "unsupported_format"
  "format_conversion_required" "old local symbol format round trip")
cp_assert_no_partial_output("${base}/copy-rt-old-lib" "old local symbol format round trip")

cp_prepare_roundtrip_project("${base}/k2-old-table")
file(READ "${base}/k2-old-table/sym-lib-table" k2_table)
string(REPLACE "(version 7)" "(version 5)" k2_table "${k2_table}")
file(WRITE "${base}/k2-old-table/sym-lib-table" "${k2_table}")
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_k2_table err_k2_table res_k2_table
  roundtrip "${base}/k2-old-table" --copy "${base}/copy-k2-old-table" --toolchain-only)
cp_expect_error("${res_k2_table}" "${out_k2_table}" "4" "unsupported_format"
  "unsupported_format" "old local library table toolchain only")
cp_assert_no_partial_output("${base}/copy-k2-old-table" "old local library table toolchain only")

# K3 conversion only rewrites sheets whose format identifier changed.
cp_prepare_roundtrip_project("${base}/k3-mixed")
file(READ "${base}/k3-mixed/power.kicad_sch" mixed_power)
string(REPLACE "(version 20260306)" "(version 20231120)" mixed_power "${mixed_power}")
file(WRITE "${base}/k3-mixed/power.kicad_sch" "${mixed_power}")
cp_snapshot("${base}/k3-mixed" k3_mixed_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_mix err_mix res_mix
  roundtrip "${base}/k3-mixed" --copy "${base}/copy-k3-mixed" --convert)
cp_assert_eq("${res_mix}" "0" "K3 mixed conversion exit (${err_mix})")
cp_assert_empty_stderr("${err_mix}" "K3 mixed conversion")
cp_json_assert_eq("${out_mix}" "format_conversion" "K3 mixed mode" "mode")
cp_json_assert_on("${out_mix}" "K3 mixed format change"
  "compatibility" "format_change")
cp_json_length("${out_mix}" mix_sources "conversion" "source_schematic_formats")
cp_assert_eq("${mix_sources}" "2" "K3 mixed source formats length")
cp_json_length("${out_mix}" mix_sheets "conversion" "converted_sheets")
cp_assert_eq("${mix_sheets}" "1" "K3 mixed converted sheets length")
cp_json_assert_eq("${out_mix}" "power.kicad_sch" "K3 mixed converted sheet"
  "conversion" "converted_sheets" 0)
cp_json_length("${out_mix}" mix_changed "changed_files")
cp_assert_eq("${mix_changed}" "1" "K3 mixed changed files length")
cp_json_assert_eq("${out_mix}" "power.kicad_sch" "K3 mixed changed file"
  "changed_files" 0)
cp_snapshot("${base}/k3-mixed" k3_mixed_after)
cp_assert_unchanged("${k3_mixed_before}" "${k3_mixed_after}"
  "K3 mixed original preservation")
cp_assert_published("${base}/copy-k3-mixed" "K3 mixed")
cp_assert_file_equal("${base}/k3-mixed/roundtrip-mini.kicad_sch"
  "${base}/copy-k3-mixed/roundtrip-mini.kicad_sch" "K3 mixed current root")
cp_assert_file_equal("${base}/k3-mixed/nested/leaf.kicad_sch"
  "${base}/copy-k3-mixed/nested/leaf.kicad_sch" "K3 mixed current leaf")
file(READ "${base}/copy-k3-mixed/power.kicad_sch" mixed_converted)
string(FIND "${mixed_converted}" "(version 20260306)" mix_pos)
if(mix_pos EQUAL -1)
  message(FATAL_ERROR "K3 mixed conversion must update the old sheet format")
endif()

# K3 case-insensitive sheet filename: conversion resolves the actual on-disk
# relative path and reports it in changed_files and converted_sheets.
if(WIN32 OR APPLE)
  cp_make_old_project("${base}/k3-case-old")
  file(RENAME "${base}/k3-case-old/power.kicad_sch"
    "${base}/k3-case-old/Power.kicad_sch")
  cp_snapshot("${base}/k3-case-old" k3_case_old_before)
  cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_case_conv err_case_conv res_case_conv
    roundtrip "${base}/k3-case-old" --copy "${base}/copy-k3-case-old" --convert)
  cp_assert_eq("${res_case_conv}" "0" "K3 case conversion exit (${err_case_conv})")
  cp_assert_empty_stderr("${err_case_conv}" "K3 case conversion")
  cp_json_assert_on("${out_case_conv}" "K3 case conversion ok" "ok")
  cp_json_length("${out_case_conv}" case_conv_sheets "conversion" "converted_sheets")
  cp_assert_eq("${case_conv_sheets}" "3" "K3 case converted sheets length")
  cp_json_assert_eq("${out_case_conv}" "Power.kicad_sch"
    "K3 case converted Power" "conversion" "converted_sheets" 1)
  cp_json_length("${out_case_conv}" case_conv_changed "changed_files")
  cp_assert_eq("${case_conv_changed}" "3" "K3 case changed files length")
  cp_json_assert_eq("${out_case_conv}" "Power.kicad_sch"
    "K3 case changed Power" "changed_files" 0)
  cp_assert_published("${base}/copy-k3-case-old" "K3 case conversion")
  file(READ "${base}/copy-k3-case-old/Power.kicad_sch" case_converted)
  string(FIND "${case_converted}" "(version 20260306)" case_pos)
  if(case_pos EQUAL -1)
    message(FATAL_ERROR "K3 case conversion did not upgrade Power.kicad_sch")
  endif()
  cp_snapshot("${base}/k3-case-old" k3_case_old_after)
  cp_assert_unchanged("${k3_case_old_before}" "${k3_case_old_after}"
    "K3 case source preservation")
endif()

# Publish race: a concurrent empty directory created at the destination between
# validation and publish must survive and never be replaced.
cp_make_old_project("${base}/k3-dest-race-src")
cp_install_stub("${base}/upgrade-race" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/upgrade-race/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/upgrade-race/bin/stub-create-destination" "race\n")
set(race_dest "${base}/race-destination")
cp_snapshot("${base}/k3-dest-race-src" race_src_before)
cp_run_stub("${base}/upgrade-race" "${base}/empty" "${base}/cwd" out_race err_race res_race
  roundtrip "${base}/k3-dest-race-src" --copy "${race_dest}" --convert)
cp_expect_error("${res_race}" "${out_race}" "1" "io_error" "publish_failed"
  "destination publish race")
cp_assert_empty_stderr("${err_race}" "destination publish race")
cp_assert_absent("${race_dest}.copperline-stage" "destination publish race staging")
if(NOT IS_DIRECTORY "${race_dest}")
  message(FATAL_ERROR "destination publish race removed the existing directory")
endif()
file(GLOB race_entries LIST_DIRECTORIES false "${race_dest}/*")
list(LENGTH race_entries race_count)
cp_assert_eq("${race_count}" "0" "destination publish race existing directory intact")
cp_snapshot("${base}/k3-dest-race-src" race_src_after)
cp_assert_unchanged("${race_src_before}" "${race_src_after}"
  "destination publish race source preservation")
file(REMOVE_RECURSE "${race_dest}")

# K3 refusal: an existing board blocks migrating only the schematic.
cp_make_old_project("${base}/k3-board")
file(WRITE "${base}/k3-board/roundtrip-mini.kicad_pcb"
  "(kicad_pcb (version 20260206) (generator \"pcbnew\"))\n")
cp_snapshot("${base}/k3-board" k3_board_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_board err_board   res_board roundtrip "${base}/k3-board" --copy "${base}/copy-k3-board" --convert)
cp_expect_error("${res_board}" "${out_board}" "4" "unsupported_scope"
  "board_incompatible" "K3 board incompatible")
cp_assert_empty_stderr("${err_board}" "K3 board incompatible")
cp_assert_no_partial_output("${base}/copy-k3-board" "K3 board incompatible")
cp_snapshot("${base}/k3-board" k3_board_after)
cp_assert_unchanged("${k3_board_before}" "${k3_board_after}"
  "K3 board source preservation")

# K3 refusal: a mixed-case board suffix still blocks converting only the
# schematic on case-insensitive hosts and stays refused everywhere.
cp_make_old_project("${base}/k3-board-mixed")
file(WRITE "${base}/k3-board-mixed/roundtrip-mini.KICAD_PCB"
  "(kicad_pcb (version 20260206) (generator \"pcbnew\"))\n")
cp_snapshot("${base}/k3-board-mixed" k3_board_mixed_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_board_mixed err_board_mixed res_board_mixed
  roundtrip "${base}/k3-board-mixed" --copy "${base}/copy-k3-board-mixed" --convert)
cp_expect_error("${res_board_mixed}" "${out_board_mixed}" "4" "unsupported_scope"
  "board_incompatible" "K3 mixed-case board incompatible")
cp_assert_empty_stderr("${err_board_mixed}" "K3 mixed-case board incompatible")
cp_assert_no_partial_output("${base}/copy-k3-board-mixed" "K3 mixed-case board incompatible")
cp_snapshot("${base}/k3-board-mixed" k3_board_mixed_after)
cp_assert_unchanged("${k3_board_mixed_before}" "${k3_board_mixed_after}"
  "K3 mixed-case board source preservation")

# K3 refusal: newer formats stay read-only and are never downgraded.
cp_prepare_roundtrip_project("${base}/k3-newer")
file(READ "${base}/k3-newer/power.kicad_sch" k3_newer_content)
string(REPLACE "(version 20260306)" "(version 20990101)" k3_newer_content
  "${k3_newer_content}")
file(WRITE "${base}/k3-newer/power.kicad_sch" "${k3_newer_content}")
cp_snapshot("${base}/k3-newer" k3_newer_before)
cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd" out_k3new err_k3new   res_k3new roundtrip "${base}/k3-newer" --copy "${base}/copy-k3-newer" --convert)
cp_expect_error("${res_k3new}" "${out_k3new}" "4" "unsupported_format"
  "unsupported_format" "K3 newer format")
cp_assert_empty_stderr("${err_k3new}" "K3 newer format")
cp_assert_no_partial_output("${base}/copy-k3-newer" "K3 newer format")
cp_snapshot("${base}/k3-newer" k3_newer_after)
cp_assert_unchanged("${k3_newer_before}" "${k3_newer_after}"
  "K3 newer source preservation")

# K3 failure cleanup: tool failure, no-op tool and corrupt conversion leave no
# destination, no staging directory and an unchanged original.
cp_make_old_project("${base}/k3-tool-fail")
cp_snapshot("${base}/k3-tool-fail" k3_tool_fail_before)
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd" out_tf err_tf   res_tf roundtrip "${base}/k3-tool-fail" --copy "${base}/copy-k3-tool-fail"   --convert)
cp_expect_error("${res_tf}" "${out_tf}" "5" "external_tool_failure"
  "conversion_failed" "K3 tool failure")
cp_assert_empty_stderr("${err_tf}" "K3 tool failure")
cp_assert_no_partial_output("${base}/copy-k3-tool-fail" "K3 tool failure")
cp_snapshot("${base}/k3-tool-fail" k3_tool_fail_after)
cp_assert_unchanged("${k3_tool_fail_before}" "${k3_tool_fail_after}"
  "K3 tool failure source preservation")

cp_make_old_project("${base}/k3-noop")
cp_snapshot("${base}/k3-noop" k3_noop_before)
cp_run_stub("${base}/upgrade-noop" "${base}/empty" "${base}/cwd" out_no err_no   res_no roundtrip "${base}/k3-noop" --copy "${base}/copy-k3-noop" --convert)
cp_expect_error("${res_no}" "${out_no}" "5" "external_tool_failure"
  "conversion_incomplete" "K3 incomplete conversion")
cp_assert_empty_stderr("${err_no}" "K3 incomplete conversion")
cp_assert_no_partial_output("${base}/copy-k3-noop" "K3 incomplete conversion")
cp_snapshot("${base}/k3-noop" k3_noop_after)
cp_assert_unchanged("${k3_noop_before}" "${k3_noop_after}"
  "K3 incomplete conversion source preservation")

cp_make_old_project("${base}/k3-corrupt")
cp_snapshot("${base}/k3-corrupt" k3_corrupt_before)
cp_run_stub("${base}/upgrade-corrupt" "${base}/empty" "${base}/cwd" out_co   err_co res_co roundtrip "${base}/k3-corrupt" --copy "${base}/copy-k3-corrupt"   --convert)
cp_expect_error("${res_co}" "${out_co}" "5" "external_tool_failure"
  "conversion_mismatch" "K3 corrupt conversion")
cp_assert_empty_stderr("${err_co}" "K3 corrupt conversion")
cp_assert_no_partial_output("${base}/copy-k3-corrupt" "K3 corrupt conversion")
cp_snapshot("${base}/k3-corrupt" k3_corrupt_after)
cp_assert_unchanged("${k3_corrupt_before}" "${k3_corrupt_after}"
  "K3 corrupt conversion source preservation")

# F3: failure cleanup removes unexpected nested tool output and restores the
# source, for an immediate tool failure and for a timeout.
cp_make_old_project("${base}/cleanup-extra-src")
cp_install_stub("${base}/cleanup-extra" "10.0.8" "${official}")
file(WRITE "${base}/cleanup-extra/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/cleanup-extra/bin/stub-upgrade-extra" "extra\n")
file(WRITE "${base}/cleanup-extra/bin/stub-upgrade-fail" "fail\n")
cp_snapshot("${base}/cleanup-extra-src" cleanup_extra_before)
cp_run_stub("${base}/cleanup-extra" "${base}/empty" "${base}/cwd" out_ce err_ce res_ce
  roundtrip "${base}/cleanup-extra-src" --copy "${base}/copy-cleanup-extra" --convert)
cp_expect_error("${res_ce}" "${out_ce}" "5" "external_tool_failure" "conversion_failed"
  "cleanup unexpected tool files")
cp_assert_empty_stderr("${err_ce}" "cleanup unexpected tool files")
cp_assert_no_partial_output("${base}/copy-cleanup-extra" "cleanup unexpected tool files")
cp_snapshot("${base}/cleanup-extra-src" cleanup_extra_after)
cp_assert_unchanged("${cleanup_extra_before}" "${cleanup_extra_after}"
  "cleanup unexpected tool files source preservation")

cp_make_old_project("${base}/cleanup-slow-src")
cp_install_stub("${base}/cleanup-slow" "10.0.8" "${official}")
file(WRITE "${base}/cleanup-slow/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/cleanup-slow/bin/stub-upgrade-extra" "extra\n")
file(WRITE "${base}/cleanup-slow/bin/stub-upgrade-sleep" "sleep\n")
cp_snapshot("${base}/cleanup-slow-src" cleanup_slow_before)
cp_run("${base}/cwd" out_cs err_cs res_cs
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/cleanup-slow/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/cleanup-slow/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "${CLI}" roundtrip "${base}/cleanup-slow-src"
  --copy "${base}/copy-cleanup-slow" --convert)
cp_expect_error("${res_cs}" "${out_cs}" "6" "timeout" "timeout"
  "cleanup after conversion timeout")
cp_assert_empty_stderr("${err_cs}" "cleanup after conversion timeout")
cp_assert_no_partial_output("${base}/copy-cleanup-slow"
  "cleanup after conversion timeout")
cp_snapshot("${base}/cleanup-slow-src" cleanup_slow_after)
cp_assert_unchanged("${cleanup_slow_before}" "${cleanup_slow_after}"
  "cleanup after conversion timeout source preservation")

# Cleanup failure (pathological depth) is reported and leaves no destination.
cp_make_old_project("${base}/cleanup-deep-src")
cp_install_stub("${base}/cleanup-deep" "10.0.8" "${official}")
file(WRITE "${base}/cleanup-deep/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/cleanup-deep/bin/stub-upgrade-deep" "deep\n")
file(WRITE "${base}/cleanup-deep/bin/stub-upgrade-fail" "fail\n")
cp_snapshot("${base}/cleanup-deep-src" cleanup_deep_before)
cp_run_stub("${base}/cleanup-deep" "${base}/empty" "${base}/cwd" out_cd err_cd res_cd
  roundtrip "${base}/cleanup-deep-src" --copy "${base}/copy-cleanup-deep" --convert)
cp_expect_error("${res_cd}" "${out_cd}" "1" "io_error" "cleanup_failed"
  "cleanup failure reported")
cp_json_get(recovery_cd recovery_err_cd "${out_cd}" error recovery)
cp_assert_match("${recovery_cd}" "/copy-cleanup-deep[.]copperline-stage'"
  "cleanup failure names the directory")
cp_assert_empty_stderr("${err_cd}" "cleanup failure reported")
cp_assert_absent("${base}/copy-cleanup-deep" "cleanup failure destination")
if(NOT EXISTS "${base}/copy-cleanup-deep.copperline-stage")
  message(FATAL_ERROR "cleanup failure did not leave the owned staging path")
endif()
file(REMOVE_RECURSE "${base}/copy-cleanup-deep.copperline-stage")
cp_snapshot("${base}/cleanup-deep-src" cleanup_deep_after)
cp_assert_unchanged("${cleanup_deep_before}" "${cleanup_deep_after}"
  "cleanup failure source preservation")

# Cleanup never follows a link inside staging or removes its unowned target.
cp_make_old_project("${base}/cleanup-link-src")
cp_install_stub("${base}/cleanup-link" "10.0.8" "${official}")
file(WRITE "${base}/cleanup-link/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/cleanup-link/bin/stub-upgrade-extra" "extra\n")
file(WRITE "${base}/cleanup-link/bin/stub-upgrade-fail" "fail\n")
cp_make_empty("${base}/unowned-target")
file(WRITE "${base}/unowned-target/keep.txt" "precious\n")
cp_snapshot("${base}/unowned-target" unowned_before)
cp_snapshot("${base}/cleanup-link-src" cleanup_link_before)
cp_run("${base}/cwd" out_cl err_cl res_cl
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/cleanup-link/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/cleanup-link/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS="
  "COPPERLINE_TEST_UNOWNED=${base}/unowned-target"
  "${CLI}" roundtrip "${base}/cleanup-link-src"
  --copy "${base}/copy-cleanup-link" --convert)
cp_expect_error("${res_cl}" "${out_cl}" "5" "external_tool_failure" "conversion_failed"
  "cleanup unowned link")
cp_assert_empty_stderr("${err_cl}" "cleanup unowned link")
cp_assert_no_partial_output("${base}/copy-cleanup-link" "cleanup unowned link")
if(NOT EXISTS "${base}/unowned-target/stub-link.txt")
  message(FATAL_ERROR "stub link did not reach the unowned target")
endif()
if(NOT EXISTS "${base}/unowned-target/keep.txt")
  message(FATAL_ERROR "cleanup removed an unowned target file")
endif()
file(REMOVE "${base}/unowned-target/stub-link.txt")
cp_snapshot("${base}/unowned-target" unowned_after)
cp_assert_unchanged("${unowned_before}" "${unowned_after}"
  "cleanup unowned target preservation")
cp_snapshot("${base}/cleanup-link-src" cleanup_link_after)
cp_assert_unchanged("${cleanup_link_before}" "${cleanup_link_after}"
  "cleanup unowned link source preservation")

# R1: staging root replacement after creation must not write into the unowned
# replacement tree or publish it; ownership uncertainty reports cleanup_failed.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_make_old_project("${base}/r1-after-dir-src")
  set(r1_after_dir_aside "${base}/r1-after-dir-aside")
  cp_snapshot("${base}/r1-after-dir-src" r1_after_dir_before)
  cp_run("${base}/cwd" out_r1ad err_r1ad res_r1ad
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/upgrade/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/upgrade/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_STAGE_SWAP_AFTER_CREATE=${r1_after_dir_aside}"
    "${FAULT_CLI}" roundtrip "${base}/r1-after-dir-src"
    --copy "${base}/copy-r1-after-dir" --convert)
  cp_expect_error("${res_r1ad}" "${out_r1ad}" "1" "io_error" "cleanup_failed"
    "R1 staging replacement after create")
  cp_assert_empty_stderr("${err_r1ad}" "R1 staging replacement after create")
  cp_assert_absent("${base}/copy-r1-after-dir" "R1 after create destination")
  if(NOT IS_DIRECTORY "${base}/copy-r1-after-dir.copperline-stage")
    message(FATAL_ERROR "R1 after create replacement directory is missing")
  endif()
  file(GLOB r1_after_dir_entries RELATIVE
    "${base}/copy-r1-after-dir.copperline-stage"
    "${base}/copy-r1-after-dir.copperline-stage/*")
  list(LENGTH r1_after_dir_entries r1_after_dir_count)
  cp_assert_eq("${r1_after_dir_count}" "0"
    "R1 after create unowned replacement must stay untouched")
  if(NOT IS_DIRECTORY "${r1_after_dir_aside}")
    message(FATAL_ERROR "R1 after create owned staging tree was lost")
  endif()
  cp_snapshot("${base}/r1-after-dir-src" r1_after_dir_after)
  cp_assert_unchanged("${r1_after_dir_before}" "${r1_after_dir_after}"
    "R1 after create source preservation")
  file(REMOVE_RECURSE "${base}/copy-r1-after-dir.copperline-stage")
  file(REMOVE_RECURSE "${r1_after_dir_aside}")

  # The parent directory changes between its check and its use.
  cp_make_old_project("${base}/parent-swap-src")
  file(MAKE_DIRECTORY "${base}/parent-swap")
  cp_run("${base}/cwd" out_swap err_swap res_swap
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/upgrade/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/upgrade/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_PARENT_SWAP=${base}/parent-swap-aside"
    "${FAULT_CLI}" roundtrip "${base}/parent-swap-src"
    --copy "${base}/parent-swap/copy" --convert)
  cp_expect_error("${res_swap}" "${out_swap}" "1" "io_error" "write_failed"
    "parent directory replacement")
  foreach(directory IN ITEMS parent-swap parent-swap-aside)
    if(NOT IS_DIRECTORY "${base}/${directory}")
      message(FATAL_ERROR "parent directory replacement: ${directory} is missing")
    endif()
    file(GLOB swap_names "${base}/${directory}/*")
    cp_assert_eq("${swap_names}" "" "parent directory replacement: ${directory}")
  endforeach()

  cp_make_old_project("${base}/r1-after-link-src")
  cp_make_empty("${base}/r1-after-link-target")
  file(WRITE "${base}/r1-after-link-target/keep.txt" "keep\n")
  set(r1_after_link_aside "${base}/r1-after-link-aside")
  cp_snapshot("${base}/r1-after-link-target" r1_after_link_target_before)
  cp_run("${base}/cwd" out_r1al err_r1al res_r1al
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/upgrade/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/upgrade/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_STAGE_SWAP_AFTER_CREATE=${r1_after_link_aside}"
    "COPPERLINE_TEST_STAGE_SWAP_TARGET=${base}/r1-after-link-target"
    "${FAULT_CLI}" roundtrip "${base}/r1-after-link-src"
    --copy "${base}/copy-r1-after-link" --convert)
  cp_expect_error("${res_r1al}" "${out_r1al}" "1" "io_error" "cleanup_failed"
    "R1 staging link replacement after create")
  cp_assert_empty_stderr("${err_r1al}" "R1 staging link replacement after create")
  cp_assert_absent("${base}/copy-r1-after-link" "R1 after link destination")
  cp_snapshot("${base}/r1-after-link-target" r1_after_link_target_after)
  cp_assert_unchanged("${r1_after_link_target_before}" "${r1_after_link_target_after}"
    "R1 after create link unowned target preservation")
  if(NOT IS_DIRECTORY "${r1_after_link_aside}")
    message(FATAL_ERROR "R1 after link owned staging tree was lost")
  endif()
  execute_process(COMMAND "${STUB_EXE}" --remove-link
    "${base}/copy-r1-after-link.copperline-stage"
    RESULT_VARIABLE r1_after_link_remove)
  cp_assert_eq("${r1_after_link_remove}" "0" "R1 after link removal")
  cp_assert_absent("${base}/copy-r1-after-link.copperline-stage"
    "R1 after link staging")
  file(REMOVE_RECURSE "${r1_after_link_aside}")

  cp_make_old_project("${base}/r1-publish-dir-src")
  set(r1_publish_dir_aside "${base}/r1-publish-dir-aside")
  cp_snapshot("${base}/r1-publish-dir-src" r1_publish_dir_before)
  cp_run("${base}/cwd" out_r1pd err_r1pd res_r1pd
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/upgrade/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/upgrade/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_STAGE_SWAP_BEFORE_PUBLISH=${r1_publish_dir_aside}"
    "${FAULT_CLI}" roundtrip "${base}/r1-publish-dir-src"
    --copy "${base}/copy-r1-publish-dir" --convert)
  cp_expect_error("${res_r1pd}" "${out_r1pd}" "1" "io_error" "cleanup_failed"
    "R1 staging replacement before publish")
  cp_assert_empty_stderr("${err_r1pd}" "R1 staging replacement before publish")
  cp_assert_absent("${base}/copy-r1-publish-dir" "R1 publish replacement destination")
  if(NOT IS_DIRECTORY "${base}/copy-r1-publish-dir.copperline-stage")
    message(FATAL_ERROR "R1 publish replacement directory is missing")
  endif()
  file(GLOB r1_publish_dir_entries RELATIVE
    "${base}/copy-r1-publish-dir.copperline-stage"
    "${base}/copy-r1-publish-dir.copperline-stage/*")
  list(LENGTH r1_publish_dir_entries r1_publish_dir_count)
  cp_assert_eq("${r1_publish_dir_count}" "0"
    "R1 publish replacement must stay untouched")
  if(NOT IS_DIRECTORY "${r1_publish_dir_aside}")
    message(FATAL_ERROR "R1 publish owned staging tree was lost")
  endif()
  cp_snapshot("${base}/r1-publish-dir-src" r1_publish_dir_after)
  cp_assert_unchanged("${r1_publish_dir_before}" "${r1_publish_dir_after}"
    "R1 publish source preservation")
  file(REMOVE_RECURSE "${base}/copy-r1-publish-dir.copperline-stage")
  file(REMOVE_RECURSE "${r1_publish_dir_aside}")

  cp_make_old_project("${base}/r1-publish-link-src")
  cp_make_empty("${base}/r1-publish-link-target")
  file(WRITE "${base}/r1-publish-link-target/keep.txt" "keep\n")
  set(r1_publish_link_aside "${base}/r1-publish-link-aside")
  cp_snapshot("${base}/r1-publish-link-target" r1_publish_link_target_before)
  cp_run("${base}/cwd" out_r1pl err_r1pl res_r1pl
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/upgrade/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/upgrade/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_STAGE_SWAP_BEFORE_PUBLISH=${r1_publish_link_aside}"
    "COPPERLINE_TEST_STAGE_SWAP_TARGET=${base}/r1-publish-link-target"
    "${FAULT_CLI}" roundtrip "${base}/r1-publish-link-src"
    --copy "${base}/copy-r1-publish-link" --convert)
  cp_expect_error("${res_r1pl}" "${out_r1pl}" "1" "io_error" "cleanup_failed"
    "R1 staging link replacement before publish")
  cp_assert_empty_stderr("${err_r1pl}" "R1 staging link replacement before publish")
  cp_assert_absent("${base}/copy-r1-publish-link" "R1 publish link destination")
  cp_snapshot("${base}/r1-publish-link-target" r1_publish_link_target_after)
  cp_assert_unchanged("${r1_publish_link_target_before}" "${r1_publish_link_target_after}"
    "R1 publish link unowned target preservation")
  if(NOT IS_DIRECTORY "${r1_publish_link_aside}")
    message(FATAL_ERROR "R1 publish link owned staging tree was lost")
  endif()
  execute_process(COMMAND "${STUB_EXE}" --remove-link
    "${base}/copy-r1-publish-link.copperline-stage"
    RESULT_VARIABLE r1_publish_link_remove)
  cp_assert_eq("${r1_publish_link_remove}" "0" "R1 publish link removal")
  cp_assert_absent("${base}/copy-r1-publish-link.copperline-stage"
    "R1 publish link staging")
  file(REMOVE_RECURSE "${r1_publish_link_aside}")
endif()

# R2: staged inventory must not follow internal links or accept nonregular items.
cp_make_old_project("${base}/r2-link-dir-src")
file(MAKE_DIRECTORY "${base}/r2-link-dir-src/a" "${base}/r2-link-dir-src/b")
file(WRITE "${base}/r2-link-dir-src/a/data.bin" "shared-bytes\n")
file(WRITE "${base}/r2-link-dir-src/b/data.bin" "shared-bytes\n")
cp_install_stub("${base}/r2-link-dir-stub" "10.0.8" "${official}")
file(WRITE "${base}/r2-link-dir-stub/bin/stub-upgrade" "upgrade\n")
file(WRITE "${base}/r2-link-dir-stub/bin/stub-upgrade-link-dir" "link\n")
cp_snapshot("${base}/r2-link-dir-src" r2_link_dir_before)
cp_run_stub("${base}/r2-link-dir-stub" "${base}/empty" "${base}/cwd"
  out_r2ld err_r2ld res_r2ld
  roundtrip "${base}/r2-link-dir-src" --copy "${base}/copy-r2-link-dir" --convert)
cp_expect_error("${res_r2ld}" "${out_r2ld}" "5" "external_tool_failure"
  "conversion_mismatch" "R2 internal directory link")
cp_assert_empty_stderr("${err_r2ld}" "R2 internal directory link")
cp_assert_no_partial_output("${base}/copy-r2-link-dir" "R2 internal directory link")
cp_snapshot("${base}/r2-link-dir-src" r2_link_dir_after)
cp_assert_unchanged("${r2_link_dir_before}" "${r2_link_dir_after}"
  "R2 internal directory link source preservation")

if(NOT WIN32)
  cp_make_old_project("${base}/r2-link-file-src")
  file(WRITE "${base}/r2-link-file-src/a.dat" "shared-bytes\n")
  file(WRITE "${base}/r2-link-file-src/b.dat" "shared-bytes\n")
  cp_install_stub("${base}/r2-link-file-stub" "10.0.8" "${official}")
  file(WRITE "${base}/r2-link-file-stub/bin/stub-upgrade" "upgrade\n")
  file(WRITE "${base}/r2-link-file-stub/bin/stub-upgrade-link-file" "link\n")
  cp_snapshot("${base}/r2-link-file-src" r2_link_file_before)
  cp_run_stub("${base}/r2-link-file-stub" "${base}/empty" "${base}/cwd"
    out_r2lf err_r2lf res_r2lf
    roundtrip "${base}/r2-link-file-src" --copy "${base}/copy-r2-link-file" --convert)
  cp_expect_error("${res_r2lf}" "${out_r2lf}" "5" "external_tool_failure"
    "conversion_mismatch" "R2 internal file link")
  cp_assert_empty_stderr("${err_r2lf}" "R2 internal file link")
  cp_assert_no_partial_output("${base}/copy-r2-link-file" "R2 internal file link")
  cp_snapshot("${base}/r2-link-file-src" r2_link_file_after)
  cp_assert_unchanged("${r2_link_file_before}" "${r2_link_file_after}"
    "R2 internal file link source preservation")

  cp_make_old_project("${base}/r2-fifo-src")
  file(WRITE "${base}/r2-fifo-src/a.dat" "shared-bytes\n")
  cp_install_stub("${base}/r2-fifo-stub" "10.0.8" "${official}")
  file(WRITE "${base}/r2-fifo-stub/bin/stub-upgrade" "upgrade\n")
  file(WRITE "${base}/r2-fifo-stub/bin/stub-upgrade-fifo" "fifo\n")
  cp_snapshot("${base}/r2-fifo-src" r2_fifo_before)
  cp_run_stub("${base}/r2-fifo-stub" "${base}/empty" "${base}/cwd"
    out_r2ff err_r2ff res_r2ff
    roundtrip "${base}/r2-fifo-src" --copy "${base}/copy-r2-fifo" --convert)
  cp_expect_error("${res_r2ff}" "${out_r2ff}" "5" "external_tool_failure"
    "conversion_mismatch" "R2 staged fifo")
  cp_assert_empty_stderr("${err_r2ff}" "R2 staged fifo")
  cp_assert_no_partial_output("${base}/copy-r2-fifo" "R2 staged fifo")
  cp_snapshot("${base}/r2-fifo-src" r2_fifo_after)
  cp_assert_unchanged("${r2_fifo_before}" "${r2_fifo_after}"
    "R2 staged fifo source preservation")
endif()

# R3: missing or renamed staging root and creation identity failure must not
# claim clean success and must report cleanup_failed.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_install_stub("${base}/r3-fail" "10.0.8" "${official}")
  file(WRITE "${base}/r3-fail/bin/stub-upgrade" "upgrade\n")
  file(WRITE "${base}/r3-fail/bin/stub-upgrade-fail" "fail\n")
  cp_make_old_project("${base}/r3-missing-src")
  set(r3_missing_aside "${base}/r3-missing-aside")
  cp_snapshot("${base}/r3-missing-src" r3_missing_before)
  cp_run("${base}/cwd" out_r3m err_r3m res_r3m
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/r3-fail/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/r3-fail/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_CLEANUP_RENAME_ROOT=${r3_missing_aside}"
    "${FAULT_CLI}" roundtrip "${base}/r3-missing-src"
    --copy "${base}/copy-r3-missing" --convert)
  cp_expect_error("${res_r3m}" "${out_r3m}" "1" "io_error" "cleanup_failed"
    "R3 missing staging root")
  cp_assert_empty_stderr("${err_r3m}" "R3 missing staging root")
  cp_assert_absent("${base}/copy-r3-missing" "R3 missing staging destination")
  if(NOT IS_DIRECTORY "${r3_missing_aside}")
    message(FATAL_ERROR "R3 missing staging root did not retain the renamed tree")
  endif()
  cp_snapshot("${base}/r3-missing-src" r3_missing_after)
  cp_assert_unchanged("${r3_missing_before}" "${r3_missing_after}"
    "R3 missing staging root source preservation")
  file(REMOVE_RECURSE "${r3_missing_aside}")

  cp_make_old_project("${base}/r3-identity-src")
  set(r3_identity_aside "${base}/r3-identity-aside")
  cp_snapshot("${base}/r3-identity-src" r3_identity_before)
  cp_run("${base}/cwd" out_r3i err_r3i res_r3i
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/upgrade/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/upgrade/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_STAGE_IDENTITY_FAIL=${r3_identity_aside}"
    "${FAULT_CLI}" roundtrip "${base}/r3-identity-src"
    --copy "${base}/copy-r3-identity" --convert)
  cp_expect_error("${res_r3i}" "${out_r3i}" "1" "io_error" "cleanup_failed"
    "R3 stage identity capture failure")
  cp_assert_empty_stderr("${err_r3i}" "R3 stage identity capture failure")
  cp_assert_absent("${base}/copy-r3-identity" "R3 identity destination")
  if(NOT IS_DIRECTORY "${base}/copy-r3-identity.copperline-stage")
    message(FATAL_ERROR "R3 identity failure deleted the unowned replacement")
  endif()
  if(NOT IS_DIRECTORY "${r3_identity_aside}")
    message(FATAL_ERROR "R3 identity failure lost the created staging tree")
  endif()
  cp_snapshot("${base}/r3-identity-src" r3_identity_after)
  cp_assert_unchanged("${r3_identity_before}" "${r3_identity_after}"
    "R3 stage identity failure source preservation")
  file(REMOVE_RECURSE "${base}/copy-r3-identity.copperline-stage")
  file(REMOVE_RECURSE "${r3_identity_aside}")
endif()

# R4: staged verification reuses the explicitly selected project file even when
# the project directory has another .kicad_pro entry.
cp_make_old_project("${base}/r4-ambiguous-src")
file(COPY_FILE "${base}/r4-ambiguous-src/roundtrip-mini.kicad_pro"
  "${base}/r4-ambiguous-src/backup.kicad_pro")
file(MAKE_DIRECTORY "${base}/r4-ambiguous-src/notes.kicad_pro")
cp_snapshot("${base}/r4-ambiguous-src" r4_ambiguous_before)
foreach(input_form kicad_pro kicad_sch)
  cp_run_stub("${base}/upgrade" "${base}/empty" "${base}/cwd"
    out_r4_${input_form} err_r4_${input_form} res_r4_${input_form}
    roundtrip "${base}/r4-ambiguous-src/roundtrip-mini.${input_form}"
    --copy "${base}/copy-r4-${input_form}" --convert)
  cp_assert_eq("${res_r4_${input_form}}" "0"
    "R4 explicit ${input_form} conversion exit (${err_r4_${input_form}})")
  cp_assert_empty_stderr("${err_r4_${input_form}}" "R4 explicit ${input_form}")
  cp_json_assert_on("${out_r4_${input_form}}" "R4 explicit ${input_form} ok" "ok")
  cp_json_assert_eq("${out_r4_${input_form}}" "format_conversion"
    "R4 explicit ${input_form} mode" "mode")
  cp_json_assert_eq("${out_r4_${input_form}}" "8"
    "R4 explicit ${input_form} file count" "copy" "file_count")
  cp_assert_published("${base}/copy-r4-${input_form}" "R4 explicit ${input_form}")
  cp_assert_file_equal("${base}/r4-ambiguous-src/backup.kicad_pro"
    "${base}/copy-r4-${input_form}/backup.kicad_pro"
    "R4 explicit ${input_form} backup preserved")
  if(NOT IS_DIRECTORY "${base}/copy-r4-${input_form}/notes.kicad_pro")
    message(FATAL_ERROR "R4 explicit ${input_form} notes directory missing")
  endif()
endforeach()
cp_snapshot("${base}/r4-ambiguous-src" r4_ambiguous_after)
cp_assert_unchanged("${r4_ambiguous_before}" "${r4_ambiguous_after}"
  "R4 ambiguous directory source preservation")

# R5: the rendered toolchain profile counts toward the 64 MiB output budget for
# new profile files and for replacements of an existing smaller profile.
cp_prepare_roundtrip_project("${base}/r5-probe-src")
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd"
  out_r5p err_r5p res_r5p
  roundtrip "${base}/r5-probe-src" --copy "${base}/copy-r5-probe" --toolchain-only)
cp_assert_eq("${res_r5p}" "0" "R5 profile probe exit (${err_r5p})")
file(SIZE "${base}/copy-r5-probe/copperline-toolchain.json" r5_profile_len)
if(r5_profile_len LESS 1)
  message(FATAL_ERROR "R5 profile probe produced an empty profile")
endif()

cp_prepare_roundtrip_project("${base}/r5-np-exact-src")
math(EXPR r5_np_target "67108864-${r5_profile_len}")
cp_upgrade_fill_to_total("${base}/r5-np-exact-src" "${r5_np_target}")
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd"
  out_r5ne err_r5ne res_r5ne
  roundtrip "${base}/r5-np-exact-src" --copy "${base}/copy-r5-np-exact" --toolchain-only)
cp_assert_eq("${res_r5ne}" "0" "R5 no-profile exact boundary exit (${err_r5ne})")
cp_assert_empty_stderr("${err_r5ne}" "R5 no-profile exact boundary")
cp_json_assert_on("${out_r5ne}" "R5 no-profile exact ok" "ok")
cp_assert_published("${base}/copy-r5-np-exact" "R5 no-profile exact")
cp_upgrade_tree_bytes("${base}/copy-r5-np-exact" r5_np_exact_bytes)
cp_assert_eq("${r5_np_exact_bytes}" "67108864" "R5 no-profile exact output bytes")

cp_prepare_roundtrip_project("${base}/r5-np-over-src")
math(EXPR r5_np_over_target "67108865-${r5_profile_len}")
cp_upgrade_fill_to_total("${base}/r5-np-over-src" "${r5_np_over_target}")
cp_snapshot("${base}/r5-np-over-src" r5_np_over_before)
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd"
  out_r5no err_r5no res_r5no
  roundtrip "${base}/r5-np-over-src" --copy "${base}/copy-r5-np-over" --toolchain-only)
cp_expect_error("${res_r5no}" "${out_r5no}" "2" "invalid_input" "limit_exceeded"
  "R5 no-profile one byte over")
cp_assert_empty_stderr("${err_r5no}" "R5 no-profile one byte over")
cp_assert_no_partial_output("${base}/copy-r5-np-over" "R5 no-profile one byte over")
cp_snapshot("${base}/r5-np-over-src" r5_np_over_after)
cp_assert_unchanged("${r5_np_over_before}" "${r5_np_over_after}"
  "R5 no-profile one byte over source preservation")

set(r5_old_profile "{\"schema\":\"copperline.toolchain.v1\",\"adapter\":\"kicad\",\"profile_id\":\"kicad-10\",\"build\":{\"version\":\"10.0.8\",\"commit\":\"${official}\"},\"libraries\":{\"symbols\":{\"fingerprint\":\"fnv1a64:017782bc0b8fe57c\"},\"footprints\":{\"fingerprint\":\"fnv1a64:ac4e8c6b11d70a54\"}}}")
string(LENGTH "${r5_old_profile}" r5_old_len)
if(r5_old_len GREATER_EQUAL r5_profile_len)
  message(FATAL_ERROR "R5 compact recorded profile is not smaller than rendered profile")
endif()

cp_prepare_roundtrip_project("${base}/r5-replace-exact-src")
file(WRITE "${base}/r5-replace-exact-src/copperline-toolchain.json"
  "${r5_old_profile}")
math(EXPR r5_replace_target "67108864-${r5_profile_len}")
math(EXPR r5_replace_source_total "${r5_replace_target}+${r5_old_len}")
cp_upgrade_fill_to_total("${base}/r5-replace-exact-src" "${r5_replace_source_total}")
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd"
  out_r5re err_r5re res_r5re
  roundtrip "${base}/r5-replace-exact-src" --copy "${base}/copy-r5-replace-exact" --toolchain-only)
cp_assert_eq("${res_r5re}" "0" "R5 replacement exact boundary exit (${err_r5re})")
cp_assert_empty_stderr("${err_r5re}" "R5 replacement exact boundary")
cp_json_assert_on("${out_r5re}" "R5 replacement exact ok" "ok")
cp_json_length("${out_r5re}" r5_re_changed "changed_files")
cp_assert_eq("${r5_re_changed}" "1" "R5 replacement changed files length")
cp_json_assert_eq("${out_r5re}" "copperline-toolchain.json"
  "R5 replacement changed profile" "changed_files" 0)
cp_assert_published("${base}/copy-r5-replace-exact" "R5 replacement exact")
cp_upgrade_tree_bytes("${base}/copy-r5-replace-exact" r5_re_exact_bytes)
cp_assert_eq("${r5_re_exact_bytes}" "67108864" "R5 replacement exact output bytes")

cp_prepare_roundtrip_project("${base}/r5-replace-over-src")
file(WRITE "${base}/r5-replace-over-src/copperline-toolchain.json"
  "${r5_old_profile}")
math(EXPR r5_replace_over_target "67108864-${r5_profile_len}")
math(EXPR r5_replace_over_total "${r5_replace_over_target}+${r5_old_len}+1")
if(r5_replace_over_total GREATER 67108864)
  message(FATAL_ERROR "R5 replacement over source fixture exceeds source budget")
endif()
cp_upgrade_fill_to_total("${base}/r5-replace-over-src" "${r5_replace_over_total}")
cp_snapshot("${base}/r5-replace-over-src" r5_re_over_before)
cp_run_stub("${base}/stub-official" "${base}/empty" "${base}/cwd"
  out_r5ro err_r5ro res_r5ro
  roundtrip "${base}/r5-replace-over-src" --copy "${base}/copy-r5-replace-over" --toolchain-only)
cp_expect_error("${res_r5ro}" "${out_r5ro}" "2" "invalid_input" "limit_exceeded"
  "R5 replacement one byte over")
cp_assert_empty_stderr("${err_r5ro}" "R5 replacement one byte over")
cp_assert_no_partial_output("${base}/copy-r5-replace-over" "R5 replacement one byte over")
cp_snapshot("${base}/r5-replace-over-src" r5_re_over_after)
cp_assert_unchanged("${r5_re_over_before}" "${r5_re_over_after}"
  "R5 replacement one byte over source preservation")

# Cover POSIX staged verification and cleanup failure paths through the
# installed CLI: permission failures, unexpected entry names, entry budgets
# and a read-only destination parent.
if(UNIX AND NOT WIN32)
  execute_process(COMMAND id -u OUTPUT_VARIABLE cov_uid
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(cov_uid STREQUAL "0")
    message(STATUS "SKIP staged failure coverage paths as root; hosted non-root job covers them")
  else()
    foreach(cov_mode chmod-file chmod-sheet chmod-subdir chmod-root
                     newline-entry long-entry many-entries chmod-parent)
      string(REPLACE "-" "_" cov_var "${cov_mode}")
      cp_make_old_project("${base}/cov-${cov_mode}-src")
      cp_install_stub("${base}/cov-${cov_mode}" "10.0.8" "${official}")
      file(WRITE "${base}/cov-${cov_mode}/bin/stub-upgrade" "upgrade\n")
      file(WRITE "${base}/cov-${cov_mode}/bin/stub-upgrade-${cov_mode}"
        "${cov_mode}\n")
      cp_run_stub("${base}/cov-${cov_mode}" "${base}/empty" "${base}/cwd"
        out_cov_${cov_var} err_cov_${cov_var} res_cov_${cov_var}
        roundtrip "${base}/cov-${cov_mode}-src"
        --copy "${base}/cov-${cov_mode}-out" --convert)
      if(cov_mode MATCHES "^chmod-(file|sheet)$"
         OR cov_mode STREQUAL "newline-entry")
        cp_expect_error("${res_cov_${cov_var}}" "${out_cov_${cov_var}}" "5"
          "external_tool_failure" "conversion_mismatch"
          "staged failure coverage ${cov_mode}")
      else()
        cp_expect_error("${res_cov_${cov_var}}" "${out_cov_${cov_var}}" "1"
          "io_error" "cleanup_failed" "staged failure coverage ${cov_mode}")
      endif()
      if(cov_mode STREQUAL "chmod-parent")
        execute_process(COMMAND chmod 755 "${base}")
      endif()
      if(IS_DIRECTORY "${base}/cov-${cov_mode}-out.copperline-stage")
        execute_process(COMMAND chmod 755
          "${base}/cov-${cov_mode}-out.copperline-stage")
        execute_process(COMMAND chmod -R u+rwX
          "${base}/cov-${cov_mode}-out.copperline-stage")
        file(REMOVE_RECURSE "${base}/cov-${cov_mode}-out.copperline-stage")
      endif()
      if(EXISTS "${base}/cov-${cov_mode}-out")
        file(REMOVE_RECURSE "${base}/cov-${cov_mode}-out")
      endif()
    endforeach()
  endif()
endif()

message(STATUS "PASS installed_roundtrip_upgrade_synthetic")
