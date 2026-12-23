cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

if(NOT DEFINED REAL_KICAD_COMMIT OR "${REAL_KICAD_COMMIT}" STREQUAL "")
  message(FATAL_ERROR "REAL_KICAD_COMMIT is required")
endif()

set(base "${WORK}/roundtrip-real-kicad")
cp_make_empty("${base}")
cp_private_temp("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")

function(cp_run_real workdir out_var err_var res_var)
  cp_run("${workdir}" out err result
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${REAL_KICAD_CLI}"
    "KICAD_SHARE=${REAL_KICAD_SHARE}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" ${ARGN})
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${result}" PARENT_SCOPE)
endfunction()

function(cp_kicad_workdir workdir out_var err_var res_var)
  cp_run("${workdir}" out err result
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${REAL_KICAD_CLI}"
    "KICAD_SHARE=${REAL_KICAD_SHARE}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${REAL_KICAD_CLI}" ${ARGN})
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${result}" PARENT_SCOPE)
endfunction()

function(cp_assert_contains text needle label)
  string(FIND "${text}" "${needle}" pos)
  if(pos EQUAL -1)
    message(FATAL_ERROR "${label}: missing expected text '${needle}'")
  endif()
endfunction()

function(cp_assert_netlist_identities netlist label)
  cp_assert_contains("${netlist}" [=[(ref "R1")]=] "${label} R1 ref")
  cp_assert_contains("${netlist}" [=[(value "10k")]=] "${label} R1 value")
  cp_assert_contains("${netlist}" "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
    "${label} R1 uuid")
  cp_assert_contains("${netlist}" [=[(ref "R2")]=] "${label} R2 ref")
  cp_assert_contains("${netlist}" [=[(value "47k")]=] "${label} R2 value")
  cp_assert_contains("${netlist}" "dddddddd-dddd-4ddd-8ddd-dddddddddddd"
    "${label} R2 uuid")
  cp_assert_contains("${netlist}" [=[(ref "TP1")]=] "${label} TP1 ref")
  cp_assert_contains("${netlist}" [=[(value "TestPoint")]=] "${label} TP1 value")
  cp_assert_contains("${netlist}" "66666666-6666-4666-8666-666666666666"
    "${label} TP1 uuid")
  cp_assert_contains("${netlist}" [=[(logical "RoundtripLocal")]=]
    "${label} local library")
  cp_assert_contains("${netlist}" [=[(uri "${KIPRJMOD}/roundtrip-local.kicad_sym")]=]
    "${label} local library uri")
endfunction()

set(fixture_files
  roundtrip-mini.kicad_pro
  roundtrip-mini.kicad_sch
  power.kicad_sch
  nested/leaf.kicad_sch
  roundtrip-local.kicad_sym
  sym-lib-table
  roundtrip-mini.kicad_dru)

# Criterion 2 and 3: edit one child field, then open, re-save and reopen the
# copy with the pinned KiCad build. Identities and values must survive.
cp_prepare_roundtrip_project("${base}/edit-src")
cp_snapshot("${base}/edit-src" edit_before)
cp_run_real("${base}/cwd" edit_out edit_err edit_res
  roundtrip "${base}/edit-src" --copy "${base}/edited"
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
cp_assert_eq("${edit_res}" "0" "real edit exit (${edit_err})")
cp_assert_empty_stderr("${edit_err}" "real edit")
cp_json_assert_on("${edit_out}" "real edit ok" "ok")
cp_json_assert_eq("${edit_out}" "copperline.roundtrip.v1" "real edit schema"
  "schema")
cp_json_assert_eq("${edit_out}" "roundtrip" "real edit operation" "operation")
cp_json_assert_eq("${edit_out}" "round_trip" "real edit mode" "mode")
cp_json_assert_eq("${edit_out}" "power.kicad_sch" "real edit sheet"
  "edit" "sheet")
cp_json_assert_eq("${edit_out}" "R2" "real edit reference" "edit" "reference")
cp_json_assert_eq("${edit_out}" "4k7" "real edit old value"
  "edit" "old_value")
cp_json_assert_eq("${edit_out}" "47k" "real edit new value"
  "edit" "new_value")
cp_json_length("${edit_out}" real_changed_len "changed_files")
cp_assert_eq("${real_changed_len}" "1" "real edit changed files length")
cp_json_assert_eq("${edit_out}" "power.kicad_sch" "real edit changed file"
  "changed_files" 0)
cp_json_assert_eq("${edit_out}" "7" "real edit file count" "copy" "file_count")
cp_json_assert_eq("${edit_out}" "10.0.9+${REAL_KICAD_COMMIT}"
  "real edit selected build" "compatibility" "selected_build")
cp_json_assert_eq("${edit_out}" "10.0.9+${REAL_KICAD_COMMIT}"
  "real edit toolchain build" "toolchain" "selected" "exact_build")
cp_json_assert_eq("${edit_out}" "supported" "real edit compatibility"
  "toolchain" "selected" "compatibility")
cp_snapshot("${base}/edit-src" edit_after)
cp_assert_unchanged("${edit_before}" "${edit_after}" "real edit source")
cp_assert_published("${base}/edited" "real edit")
cp_assert_absent("${base}/edited/roundtrip-mini.kicad_prl" "real edit no prl")
cp_assert_file_equal("${FIXTURES}/expected/roundtrip-mini-power-47k.kicad_sch"
  "${base}/edited/power.kicad_sch" "real edit exact expected bytes")
foreach(rel IN LISTS fixture_files)
  if(NOT rel STREQUAL "power.kicad_sch")
    cp_assert_file_equal("${base}/edit-src/${rel}" "${base}/edited/${rel}"
      "real edit unrelated ${rel}")
  endif()
endforeach()

cp_kicad_workdir("${base}/cwd" net_out net_err net_res
  sch export netlist --format kicadsexpr -o "${base}/before.net"
  "${base}/edited/roundtrip-mini.kicad_sch")
cp_assert_eq("${net_res}" "0" "KiCad open edited copy (${net_err})")
cp_assert_empty_stderr("${net_err}" "KiCad open edited copy")
file(READ "${base}/before.net" before_net)
cp_assert_netlist_identities("${before_net}" "netlist before re-save")

file(SHA256 "${base}/edited/roundtrip-mini.kicad_sch" edit_root_before)
cp_kicad_workdir("${base}/cwd" save_out save_err save_res
  sch upgrade --force "${base}/edited/roundtrip-mini.kicad_sch")
cp_assert_eq("${save_res}" "0" "KiCad re-save edited copy (${save_err})")
cp_assert_empty_stderr("${save_err}" "KiCad re-save edited copy")
cp_assert_contains("${save_out}" "Successfully saved" "KiCad re-save output")
file(SHA256 "${base}/edited/roundtrip-mini.kicad_sch" edit_root_after)
if(edit_root_before STREQUAL edit_root_after)
  message(FATAL_ERROR "KiCad --force did not re-save the edited root sheet")
endif()

cp_run_real("${base}/cwd" insp_r2 err_r2 res_r2
  inspect "${base}/edited" --part R2)
cp_assert_eq("${res_r2}" "0" "inspect re-saved R2 (${err_r2})")
cp_json_assert_on("${insp_r2}" "inspect re-saved ok" "ok")
cp_json_assert_eq("${insp_r2}" "roundtrip-mini" "re-saved project name"
  "project" "name")
cp_json_assert_eq("${insp_r2}" "3" "re-saved project version"
  "project" "project_version")
cp_json_assert_eq("${insp_r2}" "20260306" "re-saved schematic format"
  "project" "schematic_format")
cp_json_assert_eq("${insp_r2}" "3" "re-saved sheet count"
  "project" "sheet_count")
cp_json_assert_eq("${insp_r2}" "3" "re-saved parts count"
  "project" "parts_count")
cp_json_assert_eq("${insp_r2}" "R2" "re-saved R2 reference"
  "selection" "reference")
cp_json_assert_eq("${insp_r2}" "47k" "re-saved R2 value"
  "selection" "value")
cp_json_assert_eq("${insp_r2}" "Device:R" "re-saved R2 library"
  "selection" "library_id")
cp_json_assert_eq("${insp_r2}" "Resistor_SMD:R_0603_1608Metric"
  "re-saved R2 footprint" "selection" "footprint")
cp_json_assert_eq("${insp_r2}" "1" "re-saved R2 unit" "selection" "unit")
cp_json_assert_eq("${insp_r2}" "dddddddd-dddd-4ddd-8ddd-dddddddddddd"
  "re-saved R2 uuid" "selection" "uuid")
cp_json_assert_eq("${insp_r2}" "power.kicad_sch" "re-saved R2 sheet"
  "selection" "sheet_file")
cp_json_assert_eq("${insp_r2}" "10.0.9+${REAL_KICAD_COMMIT}"
  "re-saved selected build" "toolchain" "selected" "exact_build")

cp_run_real("${base}/cwd" insp_tp1 err_tp1 res_tp1
  inspect "${base}/edited" --part TP1)
cp_assert_eq("${res_tp1}" "0" "inspect re-saved TP1 (${err_tp1})")
cp_json_assert_on("${insp_tp1}" "inspect re-saved TP1 ok" "ok")
cp_json_assert_eq("${insp_tp1}" "TP1" "re-saved TP1 reference"
  "selection" "reference")
cp_json_assert_eq("${insp_tp1}" "TestPoint" "re-saved TP1 value"
  "selection" "value")
cp_json_assert_eq("${insp_tp1}" "RoundtripLocal:TP" "re-saved TP1 library"
  "selection" "library_id")
cp_json_assert_eq("${insp_tp1}" "66666666-6666-4666-8666-666666666666"
  "re-saved TP1 uuid" "selection" "uuid")
cp_json_assert_eq("${insp_tp1}" "nested/leaf.kicad_sch" "re-saved TP1 sheet"
  "selection" "sheet_file")

cp_run_real("${base}/cwd" insp_r1 err_r1 res_r1
  inspect "${base}/edited" --part R1)
cp_assert_eq("${res_r1}" "0" "inspect re-saved R1 (${err_r1})")
cp_json_assert_eq("${insp_r1}" "10k" "re-saved R1 value" "selection" "value")
cp_json_assert_eq("${insp_r1}" "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
  "re-saved R1 uuid" "selection" "uuid")

cp_kicad_workdir("${base}/cwd" net2_out net2_err net2_res
  sch export netlist --format kicadsexpr -o "${base}/after.net"
  "${base}/edited/roundtrip-mini.kicad_sch")
cp_assert_eq("${net2_res}" "0" "KiCad netlist after re-save (${net2_err})")
cp_assert_empty_stderr("${net2_err}" "KiCad netlist after re-save")
file(READ "${base}/after.net" after_net)
cp_assert_netlist_identities("${after_net}" "netlist after re-save")
cp_snapshot("${base}/edit-src" edit_final)
cp_assert_unchanged("${edit_before}" "${edit_final}" "real edit final source")

# K3: convert the complete hierarchy copy with the pinned toolchain, reopen it
# without rescue and re-save it. The original stays byte-identical.
cp_prepare_roundtrip_project("${base}/convert-src")
foreach(sheet roundtrip-mini.kicad_sch power.kicad_sch nested/leaf.kicad_sch)
  file(READ "${base}/convert-src/${sheet}" old_sheet)
  string(REPLACE "(version 20260306)" "(version 20231120)" old_sheet "${old_sheet}")
  file(WRITE "${base}/convert-src/${sheet}" "${old_sheet}")
endforeach()
cp_snapshot("${base}/convert-src" convert_before)
cp_run_real("${base}/cwd" conv_out conv_err conv_res
  roundtrip "${base}/convert-src" --copy "${base}/converted" --convert)
cp_assert_eq("${conv_res}" "0" "real conversion exit (${conv_err})")
cp_assert_empty_stderr("${conv_err}" "real conversion")
cp_json_assert_on("${conv_out}" "real conversion ok" "ok")
cp_json_assert_eq("${conv_out}" "format_conversion" "real conversion mode" "mode")
cp_json_assert_eq("${conv_out}" "20260306" "real conversion format"
  "formats" "schematic")
cp_json_assert_eq("${conv_out}" "20251024" "real conversion symbol format"
  "formats" "symbol")
cp_json_assert_eq("${conv_out}" "20260206" "real conversion footprint format"
  "formats" "footprint")
cp_json_assert_eq("${conv_out}" "7" "real conversion table format"
  "formats" "library_table")
cp_json_assert_eq("${conv_out}" "10.0.9+${REAL_KICAD_COMMIT}"
  "real conversion selected build" "compatibility" "selected_build")
cp_json_assert_on("${conv_out}" "real conversion format change"
  "compatibility" "format_change")
cp_json_assert_off("${conv_out}" "real conversion formats unchanged"
  "compatibility" "formats_unchanged")
cp_json_assert_on("${conv_out}" "real conversion required"
  "conversion" "required")
cp_json_assert_on("${conv_out}" "real conversion performed"
  "conversion" "performed")
cp_json_assert_on("${conv_out}" "real conversion semantic identity"
  "conversion" "semantic_identity_preserved")
cp_json_assert_eq("${conv_out}" "20260306" "real conversion target format"
  "conversion" "target_schematic_format")
cp_json_length("${conv_out}" real_conv_formats "conversion" "source_schematic_formats")
cp_assert_eq("${real_conv_formats}" "1" "real conversion source formats count")
cp_json_assert_eq("${conv_out}" "20231120" "real conversion source format"
  "conversion" "source_schematic_formats" 0)
cp_json_length("${conv_out}" real_conv_sheets "conversion" "converted_sheets")
cp_assert_eq("${real_conv_sheets}" "3" "real conversion converted sheets count")
cp_json_length("${conv_out}" real_conv_changed "changed_files")
cp_assert_eq("${real_conv_changed}" "3" "real conversion changed files count")
cp_snapshot("${base}/convert-src" convert_after)
cp_assert_unchanged("${convert_before}" "${convert_after}"
  "real conversion original preservation")
cp_assert_published("${base}/converted" "real conversion")
cp_assert_absent("${base}/converted/roundtrip-mini.kicad_prl"
  "real conversion no prl")
foreach(rel roundtrip-mini.kicad_pro roundtrip-local.kicad_sym
  sym-lib-table roundtrip-mini.kicad_dru)
  cp_assert_file_equal("${base}/convert-src/${rel}" "${base}/converted/${rel}"
    "real conversion copied ${rel}")
endforeach()
foreach(sheet roundtrip-mini.kicad_sch power.kicad_sch nested/leaf.kicad_sch)
  file(READ "${base}/converted/${sheet}" converted_content)
  cp_assert_contains("${converted_content}" "(version 20260306)"
    "real conversion profile format ${sheet}")
endforeach()
file(READ "${base}/converted/roundtrip-local.kicad_sym" real_local_lib)
cp_assert_contains("${real_local_lib}" "(version 20251024)"
  "real conversion local symbol profile format")
file(READ "${base}/converted/sym-lib-table" real_table)
cp_assert_contains("${real_table}" "(version 7)"
  "real conversion table profile format")

cp_run_real("${base}/cwd" conv_insp err_ci2 res_ci2
  inspect "${base}/converted" --part R2)
cp_assert_eq("${res_ci2}" "0" "real conversion inspect exit (${err_ci2})")
cp_json_assert_on("${conv_insp}" "real conversion inspect ok" "ok")
cp_json_assert_eq("${conv_insp}" "20260306" "real conversion inspect format"
  "project" "schematic_format")
cp_json_assert_eq("${conv_insp}" "4k7" "real conversion inspect R2 value"
  "selection" "value")
cp_json_assert_eq("${conv_insp}" "dddddddd-dddd-4ddd-8ddd-dddddddddddd"
  "real conversion inspect R2 uuid" "selection" "uuid")
cp_run_real("${base}/cwd" conv_insp_tp err_ci3 res_ci3
  inspect "${base}/converted" --part TP1)
cp_assert_eq("${res_ci3}" "0" "real conversion inspect TP1 exit (${err_ci3})")
cp_json_assert_eq("${conv_insp_tp}" "TestPoint"
  "real conversion inspect TP1 value" "selection" "value")
cp_json_assert_eq("${conv_insp_tp}" "RoundtripLocal:TP"
  "real conversion inspect TP1 library" "selection" "library_id")
cp_json_assert_eq("${conv_insp_tp}" "66666666-6666-4666-8666-666666666666"
  "real conversion inspect TP1 uuid" "selection" "uuid")

cp_kicad_workdir("${base}/cwd" conv_net_out conv_net_err conv_net_res
  sch export netlist --format kicadsexpr -o "${base}/converted.net"
  "${base}/converted/roundtrip-mini.kicad_sch")
cp_assert_eq("${conv_net_res}" "0" "KiCad reopen converted copy (${conv_net_err})")
cp_assert_empty_stderr("${conv_net_err}" "KiCad reopen converted copy")
file(READ "${base}/converted.net" converted_net)
cp_assert_contains("${converted_net}" [=[(ref "R1")]=] "converted R1 ref")
cp_assert_contains("${converted_net}" [=[(value "10k")]=] "converted R1 value")
cp_assert_contains("${converted_net}" "aaaaaaaa-aaaa-4aaa-8aaa-aaaaaaaaaaaa"
  "converted R1 uuid")
cp_assert_contains("${converted_net}" [=[(ref "R2")]=] "converted R2 ref")
cp_assert_contains("${converted_net}" [=[(value "4k7")]=] "converted R2 value")
cp_assert_contains("${converted_net}" "dddddddd-dddd-4ddd-8ddd-dddddddddddd"
  "converted R2 uuid")
cp_assert_contains("${converted_net}" [=[(ref "TP1")]=] "converted TP1 ref")
cp_assert_contains("${converted_net}" [=[(value "TestPoint")]=]
  "converted TP1 value")
cp_assert_contains("${converted_net}" "66666666-6666-4666-8666-666666666666"
  "converted TP1 uuid")
cp_assert_contains("${converted_net}" [=[(logical "RoundtripLocal")]=]
  "converted local library")
cp_assert_contains("${converted_net}"
  [=[(uri "${KIPRJMOD}/roundtrip-local.kicad_sym")]=]
  "converted local library uri")

cp_kicad_workdir("${base}/cwd" conv_save_out conv_save_err conv_save_res
  sch upgrade --force "${base}/converted/roundtrip-mini.kicad_sch")
cp_assert_eq("${conv_save_res}" "0"
  "KiCad re-save converted copy (${conv_save_err})")
cp_assert_empty_stderr("${conv_save_err}" "KiCad re-save converted copy")
cp_run_real("${base}/cwd" conv_re_tp err_rt res_rt
  inspect "${base}/converted" --part TP1)
cp_assert_eq("${res_rt}" "0" "inspect re-saved converted TP1 (${err_rt})")
cp_json_assert_eq("${conv_re_tp}" "TestPoint"
  "re-saved converted TP1 value" "selection" "value")
cp_json_assert_eq("${conv_re_tp}" "RoundtripLocal:TP"
  "re-saved converted TP1 library" "selection" "library_id")
cp_json_assert_eq("${conv_re_tp}" "66666666-6666-4666-8666-666666666666"
  "re-saved converted TP1 uuid" "selection" "uuid")
cp_run_real("${base}/cwd" conv_re_r2 err_rr res_rr
  inspect "${base}/converted" --part R2)
cp_assert_eq("${res_rr}" "0" "inspect re-saved converted R2 (${err_rr})")
cp_json_assert_eq("${conv_re_r2}" "4k7" "re-saved converted R2 value"
  "selection" "value")
cp_json_assert_eq("${conv_re_r2}" "dddddddd-dddd-4ddd-8ddd-dddddddddddd"
  "re-saved converted R2 uuid" "selection" "uuid")
cp_snapshot("${base}/convert-src" convert_final)
cp_assert_unchanged("${convert_before}" "${convert_final}"
  "real conversion final original preservation")

message(STATUS "PASS installed_roundtrip_real_kicad")
