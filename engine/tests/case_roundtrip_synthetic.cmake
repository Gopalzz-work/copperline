include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/roundtrip-synthetic")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_install_stub("${base}/stub" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")

set(fixture_files
  roundtrip-mini.kicad_pro
  roundtrip-mini.kicad_sch
  power.kicad_sch
  nested/leaf.kicad_sch
  roundtrip-local.kicad_sym
  sym-lib-table
  roundtrip-mini.kicad_dru)

# Criterion 1: no-op round trip preserves bytes for unknown fields, order,
# numeric formatting, escaped text, UTF-8 text and CRLF line endings.
cp_prepare_roundtrip_project("${base}/project-noop")
file(READ "${base}/project-noop/roundtrip-mini.kicad_sch" sch)
string(ASCII 92 bs)
set(unknown_top "\t(future_extension (keep \"Cafe ${bs}\"quoted${bs}\" Ω exact\") (coords 50.0000 50.00 0.000) (count 0010))\n")
string(REPLACE "\t(sheet_instances" "${unknown_top}\t(sheet_instances" sch "${sch}")
string(REPLACE "(lib_id \"Device:R\")\n\t\t(at 50 50 0)" "(lib_id \"Device:R\")\n\t\t(at 50.0000 50.0 0.00)" sch "${sch}")
string(REPLACE "(stroke (width 0.254) (type default))" "(stroke (width 0.25400) (type default))" sch "${sch}")
string(REPLACE "\t(paper \"A4\")" "\t(x_future_order (b 2) (a 1))\n\t(paper \"A4\")" sch "${sch}")
string(REPLACE "\n" "\r\n" sch "${sch}")
file(WRITE "${base}/project-noop/roundtrip-mini.kicad_sch" "${sch}")
cp_snapshot("${base}/project-noop" noop_before)

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
  roundtrip "${base}/project-noop" --copy "${base}/copy-noop")
cp_assert_eq("${res}" "0" "no-op round trip exit (${err})")
cp_assert_empty_stderr("${err}" "no-op round trip")
cp_json_assert_eq("${out}" "copperline.roundtrip.v1" "no-op schema" "schema")
cp_json_assert_on("${out}" "no-op ok" "ok")
cp_json_assert_eq("${out}" "roundtrip" "no-op operation" "operation")
cp_json_assert_eq("${out}" "round_trip" "no-op mode" "mode")
cp_json_assert_eq("${out}" "roundtrip-mini" "no-op project name"
  "project" "name")
cp_json_assert_eq("${out}" "3" "no-op project version"
  "project" "project_version")
cp_json_assert_eq("${out}" "20260306" "no-op schematic format"
  "project" "schematic_format")
cp_json_assert_eq("${out}" "3" "no-op sheet count" "project" "sheet_count")
cp_json_assert_eq("${out}" "3" "no-op parts count" "project" "parts_count")
cp_json_assert_eq("${out}" "1" "no-op nets count" "project" "nets_count")
cp_json_assert_eq("${out}" "7" "no-op copy file count" "copy" "file_count")
cp_json_length("${out}" changed_len "changed_files")
cp_assert_eq("${changed_len}" "0" "no-op changed files length")
cp_json_assert_type("${out}" "NULL" "no-op edit is null" "edit")
cp_json_assert_eq("${out}" "20260306" "no-op formats schematic"
  "formats" "schematic")
cp_json_assert_eq("${out}" "20251024" "no-op formats symbol"
  "formats" "symbol")
cp_json_assert_eq("${out}" "20260206" "no-op formats footprint"
  "formats" "footprint")
cp_json_assert_eq("${out}" "7" "no-op formats library table"
  "formats" "library_table")
cp_json_assert_eq("${out}" "kicad-10" "no-op target profile"
  "compatibility" "target_profile")
cp_json_assert_eq("${out}" "10.0.8+e432beac2668303194ba2040274f9e5efe773fc0"
  "no-op selected build" "compatibility" "selected_build")
cp_json_assert_type("${out}" "NULL" "no-op recorded build is null"
  "compatibility" "recorded_build")
cp_json_assert_off("${out}" "no-op format change" "compatibility" "format_change")
cp_json_assert_on("${out}" "no-op formats unchanged"
  "compatibility" "formats_unchanged")
cp_json_assert_on("${out}" "no-op libraries unchanged"
  "compatibility" "libraries_unchanged")
cp_json_assert_off("${out}" "no-op patch" "compatibility" "patch")
cp_json_assert_off("${out}" "no-op conversion required"
  "conversion" "required")
cp_json_assert_off("${out}" "no-op conversion performed"
  "conversion" "performed")
cp_json_assert_on("${out}" "no-op semantic identity"
  "conversion" "semantic_identity_preserved")
cp_json_assert_eq("${out}" "20260306" "no-op target schematic format"
  "conversion" "target_schematic_format")
cp_json_length("${out}" source_formats_len "conversion" "source_schematic_formats")
cp_assert_eq("${source_formats_len}" "1" "no-op source formats length")
cp_json_assert_eq("${out}" "20260306" "no-op source format"
  "conversion" "source_schematic_formats" 0)
cp_json_length("${out}" converted_len "conversion" "converted_sheets")
cp_assert_eq("${converted_len}" "0" "no-op converted sheets length")
cp_json_assert_eq("${out}" "10.0.8" "no-op toolchain version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out}" "e432beac2668303194ba2040274f9e5efe773fc0"
  "no-op toolchain commit" "toolchain" "selected" "commit")
cp_json_assert_eq("${out}" "machine_setting" "no-op selection reason"
  "toolchain" "selection_reason")
cp_snapshot("${base}/project-noop" noop_after)
cp_assert_unchanged("${noop_before}" "${noop_after}" "no-op source preservation")
cp_assert_published("${base}/copy-noop" "no-op")
cp_snapshot("${base}/copy-noop" noop_copy)
cp_assert_unchanged("${noop_before}" "${noop_copy}" "no-op byte preservation")

# Criterion 2: edit one supported field in a child sheet. Only that field
# changes; unrelated sheets and project settings remain byte-identical.
cp_prepare_roundtrip_project("${base}/project-edit")
cp_snapshot("${base}/project-edit" edit_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_edit err_edit res_edit
  roundtrip "${base}/project-edit" --copy "${base}/copy-edit"
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
cp_assert_eq("${res_edit}" "0" "edit exit (${err_edit})")
cp_assert_empty_stderr("${err_edit}" "edit")
cp_json_assert_eq("${out_edit}" "copperline.roundtrip.v1" "edit schema" "schema")
cp_json_assert_on("${out_edit}" "edit ok" "ok")
cp_json_assert_eq("${out_edit}" "roundtrip" "edit operation" "operation")
cp_json_assert_eq("${out_edit}" "round_trip" "edit mode" "mode")
cp_json_assert_type("${out_edit}" "OBJECT" "edit object" "edit")
cp_json_assert_eq("${out_edit}" "power.kicad_sch" "edit sheet"
  "edit" "sheet")
cp_json_assert_eq("${out_edit}" "R2" "edit reference" "edit" "reference")
cp_json_assert_eq("${out_edit}" "Value" "edit property" "edit" "property")
cp_json_assert_eq("${out_edit}" "4k7" "edit old value" "edit" "old_value")
cp_json_assert_eq("${out_edit}" "47k" "edit new value" "edit" "new_value")
cp_json_length("${out_edit}" edit_changed_len "changed_files")
cp_assert_eq("${edit_changed_len}" "1" "edit changed files length")
cp_json_assert_eq("${out_edit}" "power.kicad_sch" "edit changed file"
  "changed_files" 0)
cp_json_assert_eq("${out_edit}" "7" "edit copy file count"
  "copy" "file_count")
cp_json_assert_on("${out_edit}" "edit formats unchanged"
  "compatibility" "formats_unchanged")
cp_json_assert_off("${out_edit}" "edit conversion not required"
  "conversion" "required")
cp_snapshot("${base}/project-edit" edit_after)
cp_assert_unchanged("${edit_before}" "${edit_after}" "edit source preservation")
cp_assert_published("${base}/copy-edit" "edit")
cp_assert_file_equal("${FIXTURES}/expected/roundtrip-mini-power-47k.kicad_sch"
  "${base}/copy-edit/power.kicad_sch" "edit exact expected bytes")
foreach(rel IN LISTS fixture_files)
  if(NOT rel STREQUAL "power.kicad_sch")
    cp_assert_file_equal("${base}/project-edit/${rel}"
      "${base}/copy-edit/${rel}" "edit unrelated file ${rel}")
  endif()
endforeach()
cp_assert_absent("${base}/copy-edit/roundtrip-mini.kicad_prl" "edit no prl")
file(GLOB_RECURSE edit_files LIST_DIRECTORIES false RELATIVE
  "${base}/copy-edit" "${base}/copy-edit/*")
list(LENGTH edit_files edit_file_count)
cp_assert_eq("${edit_file_count}" "7" "edit output file count")

# Control: replacing a value with the same text changes no bytes.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_same err_same res_same
  roundtrip "${base}/project-edit" --copy "${base}/copy-same"
  --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 4k7)
cp_assert_eq("${res_same}" "0" "same-value edit exit (${err_same})")
cp_json_assert_on("${out_same}" "same-value ok" "ok")
cp_json_length("${out_same}" same_changed_len "changed_files")
cp_assert_eq("${same_changed_len}" "0" "same-value changed files length")
cp_snapshot("${base}/copy-same" same_copy)
cp_assert_unchanged("${edit_before}" "${same_copy}" "same-value byte preservation")

# Criterion 4: malformed, newer and oversized inputs refuse writes without
# partial output and preserve the original project.
cp_prepare_roundtrip_project("${base}/bad-malformed-sheet")
file(WRITE "${base}/bad-malformed-sheet/power.kicad_sch"
  "(kicad_sch (version 20260306) (uuid \"33333333-3333-4333-8333-333333333333\")\n")
cp_snapshot("${base}/bad-malformed-sheet" bad_sheet_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bad1 err_bad1 res_bad1
  roundtrip "${base}/bad-malformed-sheet" --copy "${base}/copy-bad-sheet")
cp_expect_error("${res_bad1}" "${out_bad1}" "2" "invalid_input" "malformed_sheet"
  "malformed sheet")
cp_assert_empty_stderr("${err_bad1}" "malformed sheet")
cp_assert_no_partial_output("${base}/copy-bad-sheet" "malformed sheet")
cp_snapshot("${base}/bad-malformed-sheet" bad_sheet_after)
cp_assert_unchanged("${bad_sheet_before}" "${bad_sheet_after}"
  "malformed sheet source preservation")

cp_prepare_roundtrip_project("${base}/bad-malformed-project")
file(WRITE "${base}/bad-malformed-project/roundtrip-mini.kicad_pro" "{ bad json\n")
cp_snapshot("${base}/bad-malformed-project" bad_pro_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bad2 err_bad2 res_bad2
  roundtrip "${base}/bad-malformed-project" --copy "${base}/copy-bad-pro")
cp_expect_error("${res_bad2}" "${out_bad2}" "2" "invalid_input" "malformed_project"
  "malformed project")
cp_assert_empty_stderr("${err_bad2}" "malformed project")
cp_assert_no_partial_output("${base}/copy-bad-pro" "malformed project")
cp_snapshot("${base}/bad-malformed-project" bad_pro_after)
cp_assert_unchanged("${bad_pro_before}" "${bad_pro_after}"
  "malformed project source preservation")

cp_prepare_roundtrip_project("${base}/bad-newer")
file(READ "${base}/bad-newer/power.kicad_sch" newer_content)
string(REPLACE "(version 20260306)" "(version 20990101)" newer_content
  "${newer_content}")
file(WRITE "${base}/bad-newer/power.kicad_sch" "${newer_content}")
cp_snapshot("${base}/bad-newer" bad_newer_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bad3 err_bad3 res_bad3
  roundtrip "${base}/bad-newer" --copy "${base}/copy-bad-newer")
cp_expect_error("${res_bad3}" "${out_bad3}" "4" "unsupported_format"
  "unsupported_format" "newer format")
cp_assert_empty_stderr("${err_bad3}" "newer format")
cp_assert_no_partial_output("${base}/copy-bad-newer" "newer format")
cp_snapshot("${base}/bad-newer" bad_newer_after)
cp_assert_unchanged("${bad_newer_before}" "${bad_newer_after}"
  "newer source preservation")

cp_prepare_roundtrip_project("${base}/bad-oversized-sheet")
string(REPEAT " " 131073 pad_sheet)
file(APPEND "${base}/bad-oversized-sheet/power.kicad_sch" "${pad_sheet}")
cp_snapshot("${base}/bad-oversized-sheet" big_sheet_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bad4 err_bad4 res_bad4
  roundtrip "${base}/bad-oversized-sheet" --copy "${base}/copy-big-sheet")
cp_expect_error("${res_bad4}" "${out_bad4}" "2" "invalid_input" "limit_exceeded"
  "oversized sheet")
cp_assert_empty_stderr("${err_bad4}" "oversized sheet")
cp_assert_no_partial_output("${base}/copy-big-sheet" "oversized sheet")
cp_snapshot("${base}/bad-oversized-sheet" big_sheet_after)
cp_assert_unchanged("${big_sheet_before}" "${big_sheet_after}"
  "oversized sheet source preservation")

cp_prepare_roundtrip_project("${base}/bad-oversized-project")
string(REPEAT " " 65537 pad_project)
file(APPEND "${base}/bad-oversized-project/roundtrip-mini.kicad_pro" "${pad_project}")
cp_snapshot("${base}/bad-oversized-project" big_pro_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bad5 err_bad5 res_bad5
  roundtrip "${base}/bad-oversized-project" --copy "${base}/copy-big-pro")
cp_expect_error("${res_bad5}" "${out_bad5}" "2" "invalid_input" "limit_exceeded"
  "oversized project file")
cp_assert_empty_stderr("${err_bad5}" "oversized project file")
cp_assert_no_partial_output("${base}/copy-big-pro" "oversized project file")
cp_snapshot("${base}/bad-oversized-project" big_pro_after)
cp_assert_unchanged("${big_pro_before}" "${big_pro_after}"
  "oversized project source preservation")

cp_prepare_roundtrip_project("${base}/bad-oversized-file")
string(REPEAT "A" 1048576 big_chunk)
foreach(i RANGE 1 9)
  file(APPEND "${base}/bad-oversized-file/oversized.bin" "${big_chunk}")
endforeach()
cp_snapshot("${base}/bad-oversized-file" big_file_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bad6 err_bad6 res_bad6
  roundtrip "${base}/bad-oversized-file" --copy "${base}/copy-big-file")
cp_expect_error("${res_bad6}" "${out_bad6}" "2" "invalid_input" "limit_exceeded"
  "oversized unrelated file")
cp_assert_empty_stderr("${err_bad6}" "oversized unrelated file")
cp_assert_no_partial_output("${base}/copy-big-file" "oversized unrelated file")
cp_snapshot("${base}/bad-oversized-file" big_file_after)
cp_assert_unchanged("${big_file_before}" "${big_file_after}"
  "oversized unrelated file source preservation")

# Destination safety and edit target validation.
cp_prepare_roundtrip_project("${base}/project-dest")
cp_make_empty("${base}/existing-dest")
file(WRITE "${base}/existing-dest/keep.txt" "keep\n")
cp_snapshot("${base}/existing-dest" existing_before)
cp_snapshot("${base}/project-dest" dest_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_dest err_dest res_dest
  roundtrip "${base}/project-dest" --copy "${base}/existing-dest")
cp_expect_error("${res_dest}" "${out_dest}" "2" "invalid_input" "destination_exists"
  "existing destination")
cp_assert_empty_stderr("${err_dest}" "existing destination")
cp_snapshot("${base}/existing-dest" existing_after)
cp_assert_unchanged("${existing_before}" "${existing_after}"
  "existing destination must stay intact")
cp_snapshot("${base}/project-dest" dest_after)
cp_assert_unchanged("${dest_before}" "${dest_after}" "destination source preservation")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_inside err_inside res_inside
  roundtrip "${base}/project-dest" --copy "${base}/project-dest/inside-copy")
cp_expect_error("${res_inside}" "${out_inside}" "2" "invalid_input"
  "invalid_destination" "destination inside project")
cp_assert_empty_stderr("${err_inside}" "destination inside project")
cp_assert_absent("${base}/project-dest/inside-copy" "inside destination")
cp_snapshot("${base}/project-dest" inside_after)
cp_assert_unchanged("${dest_before}" "${inside_after}" "inside source preservation")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_t1 err_t1 res_t1
  roundtrip "${base}/project-dest" --copy "${base}/copy-t1"
  --edit-sheet missing.kicad_sch --edit-ref R2 --edit-value 47k)
cp_expect_error("${res_t1}" "${out_t1}" "2" "invalid_input" "invalid_target"
  "missing edit sheet")
cp_assert_no_partial_output("${base}/copy-t1" "missing edit sheet")

cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_t2 err_t2 res_t2
  roundtrip "${base}/project-dest" --copy "${base}/copy-t2"
  --edit-sheet power.kicad_sch --edit-ref MISSING --edit-value 47k)
cp_expect_error("${res_t2}" "${out_t2}" "2" "invalid_input" "invalid_target"
  "missing edit reference")
cp_assert_no_partial_output("${base}/copy-t2" "missing edit reference")

cp_snapshot("${base}/project-dest" targets_after)
cp_assert_unchanged("${dest_before}" "${targets_after}" "target source preservation")

# Usage errors.
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u1 err_u1 res_u1
  roundtrip "${base}/project-dest")
cp_expect_error("${res_u1}" "${out_u1}" "2" "invalid_input" "usage"
  "missing copy option")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u2 err_u2 res_u2
  roundtrip "${base}/project-dest" --copy "${base}/copy-u2"
  --toolchain-only --convert)
cp_expect_error("${res_u2}" "${out_u2}" "2" "invalid_input" "usage"
  "conflicting modes")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_u3 err_u3 res_u3
  roundtrip "${base}/project-dest" --copy "${base}/copy-u3"
  --toolchain-only --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
cp_expect_error("${res_u3}" "${out_u3}" "2" "invalid_input" "usage"
  "mode with edit")
cp_assert_no_partial_output("${base}/copy-u2" "conflicting modes")
cp_assert_no_partial_output("${base}/copy-u3" "mode with edit")

message(STATUS "PASS installed_roundtrip_synthetic")
