cmake_policy(SET CMP0054 NEW)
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
string(REPEAT " " 16777217 pad_sheet)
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
foreach(i RANGE 1 17)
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

# The copy must not get into the installed libraries, also when the path of the
# installation or the path of the copy has a link.
cp_snapshot("${base}/stub/share" libraries_before)
set(guard_installs "${base}/stub")
if(NOT CMAKE_HOST_WIN32)
  file(CREATE_LINK "${base}/stub" "${base}/stub-link" SYMBOLIC)
  list(APPEND guard_installs "${base}/stub-link")
endif()
foreach(install IN LISTS guard_installs)
  foreach(output IN LISTS guard_installs)
    cp_run_stub("${install}" "${base}/empty" "${base}/cwd" out err res
      roundtrip "${base}/project-noop" --copy
      "${output}/share/kicad/symbols/copy")
    cp_expect_error("${res}" "${out}" "2" "invalid_input"
      "invalid_destination" "destination in the libraries")
  endforeach()
endforeach()
cp_snapshot("${base}/stub/share" libraries_after)
cp_assert_unchanged("${libraries_before}" "${libraries_after}"
  "destination in the libraries")
if(NOT CMAKE_HOST_WIN32)
  file(CREATE_LINK "${base}/project-noop" "${base}/project-link" SYMBOLIC)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out err res
    roundtrip "${base}/project-noop" --copy "${base}/project-link/copy")
  cp_expect_error("${res}" "${out}" "2" "invalid_input"
    "invalid_destination" "destination in the linked project")
endif()

# An installation that an incomplete search did not find is protected too. The
# command does not know its libraries, so it refuses each destination.
set(workdir "${base}/cwd")
set(temporary "${base}/hidden-kicad-tmp")
file(MAKE_DIRECTORY "${temporary}")
cp_install_stub("${base}/hidden-kicad" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
cp_unread_searches("${base}" "${base}/hidden-kicad/bin")
set(unread_cli "${base}/stub/bin/kicad-cli${EXE_SUFFIX}")
cp_snapshot("${base}/hidden-kicad" unread_before)
foreach(name IN LISTS UNREAD_NAMES)
  foreach(output "${base}/hidden-kicad/share/kicad/new" "${base}/hidden-kicad-new")
    if(output MATCHES "hidden-kicad-new$" AND NOT name STREQUAL "entry_1025")
      continue()
    endif()
    cp_refuse_search("incomplete search ${name}, ${output}" "${UNREAD_${name}}"
      "${unread_cli}" roundtrip "${base}/project-noop" --copy "${output}")
    cp_assert_absent("${output}" "incomplete search ${name}")
    cp_assert_absent("${output}.copperline-stage" "incomplete search ${name}")
  endforeach()
  # A command that only reads continues.
  cp_run_search("${UNREAD_${name}}" "${unread_cli}" inspect
    "${base}/project-noop")
  cp_assert_eq("${result}" "0" "inspect with search ${name} (${out})")
endforeach()
# A complete search finds the libraries.
cp_run_search("${base}/hidden-kicad/bin" "${unread_cli}" roundtrip "${base}/project-noop" --copy
  "${base}/hidden-kicad/share/kicad/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input" "invalid_destination"
  "complete search")
cp_snapshot("${base}/hidden-kicad" unread_after)
cp_assert_unchanged("${unread_before}" "${unread_after}"
  "libraries of the other installation")
cp_protect_installations("${base}" "${base}/stub" invalid_destination
  roundtrip "${base}/project-noop" --copy OUTPUT)
# KiCad must not get a directory for temporary files in other libraries.
cp_beside_old("round trip" 0 roundtrip "${base}/project-noop" --copy OUTPUT)

# Other spellings of the destination and of PATH name the same installation.
set(search_share "${base}/stub/share/kicad")
set(spelled "${base}/hidden-kicad")
file(REAL_PATH "${spelled}" spelled_real)
string(TOUPPER "${spelled}" spelled_upper)
set(spellings "${spelled}" "${spelled_real}" "${base}/cwd/../hidden-kicad"
  "${base}/linked-kicad")
if(CMAKE_HOST_WIN32)
  # A junction needs no right of an administrator.
  file(TO_NATIVE_PATH "${base}/linked-kicad" native_link)
  file(TO_NATIVE_PATH "${spelled}" native_target)
  execute_process(COMMAND cmd /c mklink /J "${native_link}" "${native_target}"
    RESULT_VARIABLE link_result OUTPUT_QUIET ERROR_QUIET)
  cp_assert_eq("${link_result}" "0" "junction")
else()
  file(CREATE_LINK "${spelled}" "${base}/linked-kicad" SYMBOLIC)
endif()
if(EXISTS "${spelled_upper}")
  list(APPEND spellings "${spelled_upper}")
endif()
foreach(install IN LISTS spellings)
  foreach(output IN LISTS spellings)
    # Each spelling of one with the first spelling of the other one.
    if(NOT install STREQUAL spelled AND NOT output STREQUAL spelled)
      continue()
    endif()
    cp_run_search("${install}/bin" "${unread_cli}" roundtrip
      "${base}/project-noop" --copy "${output}/share/kicad/new")
    cp_expect_error("${result}" "${out}" "2" "invalid_input"
      "invalid_destination" "PATH ${install}, output ${output}")
    cp_assert_absent("${spelled}/share/kicad/new" "output ${output}")
  endforeach()
endforeach()
# The libraries beside a link to the directory of the program, with each form
# that an entry of PATH can have.
set(beside "${base}/beside")
file(MAKE_DIRECTORY "${beside}/share/kicad/template")
if(CMAKE_HOST_WIN32)
  file(TO_NATIVE_PATH "${beside}" native_link)
  file(TO_NATIVE_PATH "${spelled}/bin" native_target)
  execute_process(COMMAND cmd /c mklink /J "${native_link}\\bin"
    "${native_target}" RESULT_VARIABLE link_result OUTPUT_QUIET ERROR_QUIET)
  cp_assert_eq("${link_result}" "0" "junction of the programs")
  set(entries "${native_link}\\bin" "${native_link}\\bin\\."
    "${native_link}\\\\bin\\\\")
else()
  file(CREATE_LINK "${spelled}/bin" "${beside}/bin" SYMBOLIC)
endif()
foreach(entry "${beside}/bin" "${beside}/bin/." "${beside}//bin/./" ${entries})
  cp_run_search("${entry}" "${unread_cli}" roundtrip "${base}/project-noop"
    --copy "${beside}/share/kicad/new")
  cp_expect_error("${result}" "${out}" "2" "invalid_input"
    "invalid_destination" "PATH entry ${entry}")
  cp_assert_absent("${beside}/share/kicad/new" "PATH entry ${entry}")
endforeach()
# The 3D models can be behind a link too.
file(MAKE_DIRECTORY "${base}/models")
if(CMAKE_HOST_WIN32)
  file(TO_NATIVE_PATH "${spelled}/share/kicad/3dmodels" native_link)
  file(TO_NATIVE_PATH "${base}/models" native_target)
  execute_process(COMMAND cmd /c mklink /J "${native_link}" "${native_target}"
    RESULT_VARIABLE link_result OUTPUT_QUIET ERROR_QUIET)
  cp_assert_eq("${link_result}" "0" "junction of the models")
else()
  file(CREATE_LINK "${base}/models" "${spelled}/share/kicad/3dmodels" SYMBOLIC)
endif()
cp_run_search("${spelled}/bin" "${unread_cli}" roundtrip
  "${base}/project-noop" --copy "${base}/models/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input"
  "invalid_destination" "output in the linked models")
cp_assert_absent("${base}/models/new" "output in the linked models")
# Without a target, this link stops nothing.
file(REMOVE_RECURSE "${base}/models")
cp_run_search("${spelled}/bin" "${unread_cli}" roundtrip
  "${base}/project-noop" --copy "${base}/models-free")
cp_assert_eq("${result}" "0" "models without a target: exit (${out})")
cp_run_search("${spelled}/bin" "${unread_cli}" roundtrip
  "${base}/project-noop" --copy "${spelled}/share/kicad/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input"
  "invalid_destination" "models without a target")
file(REMOVE "${spelled}/share/kicad/3dmodels")
# A parent that does not exist gives no new directory.
cp_run_search("${spelled}/bin" "${unread_cli}" roundtrip
  "${base}/project-noop" --copy "${spelled}/share/kicad/none/new")
cp_expect_error("${result}" "${out}" "2" "invalid_input"
  "invalid_destination" "output below a missing directory")
cp_snapshot("${base}/hidden-kicad" unread_after)
cp_assert_unchanged("${unread_before}" "${unread_after}"
  "libraries with other spellings")

# Usual setups. A copy to another directory works in each one, and the libraries
# stay protected. The other arguments are the directories of the libraries.
function(cp_setup label path cli share)
  set(search_share "${share}")
  file(REMOVE_RECURSE "${base}/setup-free")
  cp_run_search("${path}" "${cli}" roundtrip "${base}/project-setup" --copy
    "${base}/setup-free")
  cp_assert_eq("${result}" "0" "${label}: exit (${out})")
  foreach(library IN LISTS ARGN)
    cp_run_search("${path}" "${cli}" roundtrip "${base}/project-setup" --copy
      "${library}/new")
    cp_expect_error("${result}" "${out}" "2" "invalid_input"
      "invalid_destination" "${label}: ${library}")
    cp_assert_absent("${library}/new" "${label}: ${library}")
  endforeach()
endfunction()
# The host can have a KiCad too, so the project records the build.
file(COPY "${base}/project-noop/" DESTINATION "${base}/project-setup")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/project-setup/copperline-toolchain.json")
set(commit "e432beac2668303194ba2040274f9e5efe773fc0")
set(setups "${base}/setups")

# Scoop has a small program for each program in one directory with another name.
set(shims "${setups}/scoop/shims")
set(real "${setups}/scoop/apps/kicad/current")
cp_install_stub("${setups}/scoop/shim" "10.0.8" "${commit}")
file(RENAME "${setups}/scoop/shim/bin" "${shims}")
cp_install_stub("${real}" "10.0.8" "${commit}")
cp_stub_cli(real_cli "${real}")
set(shim_cli "${shims}/kicad-cli${EXE_SUFFIX}")
set(real_share "${real}/share/kicad")
cp_setup("Scoop with KICAD_CLI" "${shims}" "${real_cli}" "" "${real_share}")
cp_setup("Scoop with both settings" "${shims}" "${real_cli}" "${real_share}"
  "${real_share}")
cp_setup("Scoop without settings" "${shims}${CP_PATH_SEP}${real}/bin" "" ""
  "${real_share}")
cp_setup("Scoop with KICAD_SHARE" "${shims}" "" "${real_share}" "${real_share}")
cp_setup("Scoop with the small program" "${shims}" "${shim_cli}" "${real_share}"
  "${real_share}")

# Debian, and a script of the user beside it.
cp_install_stub("${setups}/debian/usr" "10.0.8" "${commit}")
set(usr "${setups}/debian/usr")
file(COPY "${shims}/" DESTINATION "${setups}/home/scripts")
cp_setup("Debian" "${usr}/bin" "" "" "${usr}/share/kicad")
cp_setup("script and Debian" "${setups}/home/scripts${CP_PATH_SEP}${usr}/bin" ""
  "" "${usr}/share/kicad")

# The application bundle of macOS, and the link to it from Homebrew.
set(bundle "${setups}/KiCad.app/Contents")
cp_install_stub("${bundle}" "10.0.8" "${commit}")
file(RENAME "${bundle}/bin" "${bundle}/MacOS")
file(RENAME "${bundle}/share/kicad" "${bundle}/SharedSupport")
cp_setup("macOS" "${bundle}/MacOS" "" "" "${bundle}/SharedSupport")
cp_setup("macOS with KICAD_SHARE" "${bundle}/MacOS" "${real_cli}" "${real_share}"
  "${bundle}/SharedSupport" "${real_share}")
if(NOT CMAKE_HOST_WIN32)
  file(CREATE_LINK "usr/bin" "${setups}/debian/bin" SYMBOLIC)
  cp_setup("Debian with /bin" "${setups}/debian/bin${CP_PATH_SEP}${usr}/bin" ""
    "" "${usr}/share/kicad")
  # The libraries beside the link and beside the real program.
  file(MAKE_DIRECTORY "${setups}/brew/bin"
    "${setups}/brew/share/kicad/template")
  file(COPY "${shims}/" DESTINATION "${setups}/brew/bin")
  file(REMOVE "${setups}/brew/bin/kicad-cli")
  file(CREATE_LINK "${bundle}/MacOS/kicad-cli" "${setups}/brew/bin/kicad-cli"
    SYMBOLIC)
  cp_setup("Homebrew" "${setups}/brew/bin" "" "" "${bundle}/SharedSupport"
    "${setups}/brew/share/kicad")
endif()
cp_in_user_directory("${setups}" "${real}" "${base}/project-setup"
  invalid_destination roundtrip PROJECT --copy OUTPUT)
# One directory of the libraries is sufficient.
foreach(name template symbols footprints 3dmodels)
  file(REMOVE_RECURSE "${setups}/home/.local/share")
  file(MAKE_DIRECTORY "${setups}/home/.local/share/kicad/${name}")
  cp_setup("only ${name}" "${setups}/home/.local/bin"
    "${setups}/home/.local/bin/kicad-cli${EXE_SUFFIX}"
    "${real_share}" "${setups}/home/.local/share/kicad")
endforeach()
set(search_share "")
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

# POSIX destination backslash: a backslash is a valid file name character on
# POSIX, so it must never split the destination as a Windows separator and
# publish under a different path.
if(NOT WIN32)
  cp_prepare_roundtrip_project("${base}/posix-backslash-src")
  cp_snapshot("${base}/posix-backslash-src" posix_backslash_before)
  cp_make_empty("${base}/bs-parent")
  cp_make_empty("${base}/bs-parent/a")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_bs err_bs res_bs
    roundtrip "${base}/posix-backslash-src" --copy "${base}/bs-parent/a\\b")
  cp_expect_error("${res_bs}" "${out_bs}" "2" "invalid_input"
    "invalid_destination" "POSIX backslash destination")
  cp_assert_empty_stderr("${err_bs}" "POSIX backslash destination")
  cp_assert_absent("${base}/bs-parent/a\\b" "POSIX backslash literal destination")
  cp_assert_absent("${base}/bs-parent/a/b" "POSIX backslash split destination")
  cp_snapshot("${base}/posix-backslash-src" posix_backslash_after)
  cp_assert_unchanged("${posix_backslash_before}" "${posix_backslash_after}"
    "POSIX backslash source preservation")
endif()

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

# Destination safety: an existing staging path is refused and preserved, and a
# dangling symbolic link at the destination is an existing destination.
cp_prepare_roundtrip_project("${base}/project-stage-exists")
cp_make_empty("${base}/stage-exists.copperline-stage")
file(WRITE "${base}/stage-exists.copperline-stage/keep.txt" "keep\n")
cp_snapshot("${base}/stage-exists.copperline-stage" stage_exists_before)
cp_snapshot("${base}/project-stage-exists" stage_src_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_stage err_stage res_stage
  roundtrip "${base}/project-stage-exists" --copy "${base}/stage-exists")
cp_expect_error("${res_stage}" "${out_stage}" "2" "invalid_input" "staging_exists"
  "existing staging path")
cp_assert_empty_stderr("${err_stage}" "existing staging path")
cp_assert_absent("${base}/stage-exists" "existing staging path destination")
cp_snapshot("${base}/stage-exists.copperline-stage" stage_exists_after)
cp_assert_unchanged("${stage_exists_before}" "${stage_exists_after}"
  "existing staging path preservation")
cp_snapshot("${base}/project-stage-exists" stage_src_after)
cp_assert_unchanged("${stage_src_before}" "${stage_src_after}"
  "existing staging source preservation")

cp_prepare_roundtrip_project("${base}/project-dangling-dest")
cp_snapshot("${base}/project-dangling-dest" dangling_src_before)
file(CREATE_LINK "${base}/missing-dangling-target" "${base}/dangling-dest"
  SYMBOLIC RESULT dangling_link_result)
if(dangling_link_result STREQUAL "0")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_dangling err_dangling res_dangling
    roundtrip "${base}/project-dangling-dest" --copy "${base}/dangling-dest")
  cp_expect_error("${res_dangling}" "${out_dangling}" "2" "invalid_input"
    "destination_exists" "dangling destination refusal")
  cp_assert_empty_stderr("${err_dangling}" "dangling destination refusal")
  cp_assert_absent("${base}/dangling-dest.copperline-stage"
    "dangling destination staging")
  if(NOT IS_SYMLINK "${base}/dangling-dest")
    message(FATAL_ERROR "dangling destination link was removed or replaced")
  endif()
  file(READ_SYMLINK "${base}/dangling-dest" dangling_target)
  string(REPLACE "\\" "/" dangling_target_norm "${dangling_target}")
  cp_assert_eq("${dangling_target_norm}" "${base}/missing-dangling-target"
    "dangling destination target preserved")
  cp_snapshot("${base}/project-dangling-dest" dangling_src_after)
  cp_assert_unchanged("${dangling_src_before}" "${dangling_src_after}"
    "dangling destination source preservation")
elseif(UNIX)
  message(FATAL_ERROR "dangling destination symlink setup failed: ${dangling_link_result}")
endif()

# Close failures on both copy handles must propagate as write_failed with no
# destination or staging output and an intact source.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_stub_cli(close_stub_cli "${base}/stub")
  cp_stub_share(close_stub_share "${base}/stub")
  foreach(role source destination)
    cp_prepare_roundtrip_project("${base}/close-${role}")
    file(WRITE "${base}/close-${role}/extra.bin" "payload\n")
    cp_snapshot("${base}/close-${role}" close_${role}_before)
    cp_run("${base}/cwd" out_close err_close res_close
      "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${close_stub_cli}"
      "KICAD_SHARE=${close_stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "COPPERLINE_TEST_FAIL_CLOSE=${role}:extra.bin"
      "${FAULT_CLI}" roundtrip "${base}/close-${role}"
      --copy "${base}/copy-close-${role}")
    cp_expect_error("${res_close}" "${out_close}" "1" "io_error" "write_failed"
      "close failure ${role}")
    cp_assert_empty_stderr("${err_close}" "close failure ${role}")
    cp_assert_no_partial_output("${base}/copy-close-${role}"
      "close failure ${role}")
    cp_snapshot("${base}/close-${role}" close_${role}_after)
    cp_assert_unchanged("${close_${role}_before}" "${close_${role}_after}"
      "close failure ${role} source preservation")
  endforeach()
endif()

# N4: close failures on the edit path classify as write_failed with no output.
if(DEFINED FAULT_CLI AND EXISTS "${FAULT_CLI}")
  cp_stub_cli(edit_close_stub_cli "${base}/stub")
  cp_stub_share(edit_close_stub_share "${base}/stub")
  foreach(slot 2 3)
    cp_prepare_roundtrip_project("${base}/edit-close-source-${slot}")
    cp_snapshot("${base}/edit-close-source-${slot}" edit_close_src_${slot}_before)
    cp_run("${base}/cwd" out_ecs err_ecs res_ecs
      "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${edit_close_stub_cli}"
      "KICAD_SHARE=${edit_close_stub_share}"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "COPPERLINE_TEST_FAIL_CLOSE=source:power.kicad_sch:${slot}"
      "${FAULT_CLI}" roundtrip "${base}/edit-close-source-${slot}"
      --copy "${base}/copy-edit-close-source-${slot}"
      --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
    cp_expect_error("${res_ecs}" "${out_ecs}" "1" "io_error" "write_failed"
      "edit source close failure ${slot}")
    cp_assert_empty_stderr("${err_ecs}" "edit source close failure ${slot}")
    cp_assert_no_partial_output("${base}/copy-edit-close-source-${slot}"
      "edit source close failure ${slot}")
    cp_snapshot("${base}/edit-close-source-${slot}" edit_close_src_${slot}_after)
    cp_assert_unchanged("${edit_close_src_${slot}_before}"
      "${edit_close_src_${slot}_after}"
      "edit source close failure ${slot} source preservation")
  endforeach()
  cp_prepare_roundtrip_project("${base}/edit-close-destination")
  cp_snapshot("${base}/edit-close-destination" edit_close_dst_before)
  cp_run("${base}/cwd" out_ecd err_ecd res_ecd
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${edit_close_stub_cli}"
    "KICAD_SHARE=${edit_close_stub_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "COPPERLINE_TEST_FAIL_CLOSE=destination:power.kicad_sch:1"
    "${FAULT_CLI}" roundtrip "${base}/edit-close-destination"
    --copy "${base}/copy-edit-close-destination"
    --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
  cp_expect_error("${res_ecd}" "${out_ecd}" "1" "io_error" "write_failed"
    "edit destination close failure")
  cp_assert_empty_stderr("${err_ecd}" "edit destination close failure")
  cp_assert_no_partial_output("${base}/copy-edit-close-destination"
    "edit destination close failure")
  cp_snapshot("${base}/edit-close-destination" edit_close_dst_after)
  cp_assert_unchanged("${edit_close_dst_before}" "${edit_close_dst_after}"
    "edit destination close failure source preservation")
endif()

# Drive-root destination parent split must keep the root separator.
if(WIN32)
  cp_prepare_roundtrip_project("${base}/drive-root-src")
  cp_snapshot("${base}/drive-root-src" drive_root_before)
  string(SUBSTRING "${base}" 0 2 drive_prefix)
  string(RANDOM LENGTH 16 ALPHABET "0123456789abcdef" drive_token)
  set(drive_dest "${drive_prefix}/${drive_token}-copperline")
  if(EXISTS "${drive_dest}" OR EXISTS "${drive_dest}.copperline-stage")
    message(FATAL_ERROR "Drive root destination already exists: ${drive_dest}")
  endif()
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_drive err_drive res_drive
    roundtrip "${base}/drive-root-src" --copy "${drive_dest}")
  cp_assert_eq("${res_drive}" "0" "drive root destination exit (${err_drive})")
  cp_assert_empty_stderr("${err_drive}" "drive root destination")
  cp_json_assert_on("${out_drive}" "drive root destination ok" "ok")
  cp_json_assert_eq("${out_drive}" "7" "drive root copy file count"
    "copy" "file_count")
  cp_assert_published("${drive_dest}" "drive root destination")
  cp_assert_file_equal("${base}/drive-root-src/roundtrip-mini.kicad_pro"
    "${drive_dest}/roundtrip-mini.kicad_pro" "drive root copied project")
  cp_snapshot("${base}/drive-root-src" drive_root_after)
  cp_assert_unchanged("${drive_root_before}" "${drive_root_after}"
    "drive root source preservation")
  file(REMOVE_RECURSE "${drive_dest}")
endif()

# Case-insensitive sheet filenames: an on-disk capitalization mismatch must
# resolve to the actual file and apply exactly the requested edit.
if(WIN32 OR APPLE)
  cp_prepare_roundtrip_project("${base}/case-edit")
  file(RENAME "${base}/case-edit/power.kicad_sch"
    "${base}/case-edit/Power.kicad_sch")
  cp_snapshot("${base}/case-edit" case_edit_before)
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_case_edit err_case_edit res_case_edit
    roundtrip "${base}/case-edit" --copy "${base}/copy-case-edit"
    --edit-sheet power.kicad_sch --edit-ref R2 --edit-value 47k)
  cp_assert_eq("${res_case_edit}" "0" "case-mismatch edit exit (${err_case_edit})")
  cp_assert_empty_stderr("${err_case_edit}" "case-mismatch edit")
  cp_json_assert_on("${out_case_edit}" "case-mismatch edit ok" "ok")
  cp_json_assert_eq("${out_case_edit}" "Power.kicad_sch"
    "case-mismatch edit sheet" "edit" "sheet")
  cp_json_length("${out_case_edit}" case_edit_changed "changed_files")
  cp_assert_eq("${case_edit_changed}" "1" "case-mismatch edit changed length")
  cp_json_assert_eq("${out_case_edit}" "Power.kicad_sch"
    "case-mismatch edit changed file" "changed_files" 0)
  cp_assert_published("${base}/copy-case-edit" "case-mismatch edit")
  cp_assert_file_equal("${FIXTURES}/expected/roundtrip-mini-power-47k.kicad_sch"
    "${base}/copy-case-edit/Power.kicad_sch" "case-mismatch edit exact bytes")
  cp_snapshot("${base}/case-edit" case_edit_after)
  cp_assert_unchanged("${case_edit_before}" "${case_edit_after}"
    "case-mismatch edit source preservation")
endif()

# Budget boundaries: subdirectories, file counts, nesting, file size and total.
cp_prepare_roundtrip_project("${base}/budget-dirs")
foreach(i RANGE 1 14)
  set(dir "s${i}")
  file(MAKE_DIRECTORY "${base}/budget-dirs/${dir}")
  file(WRITE "${base}/budget-dirs/${dir}/f.txt" "x\n")
endforeach()
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_d15 err_d15 res_d15
  roundtrip "${base}/budget-dirs" --copy "${base}/copy-dirs-15")
cp_assert_eq("${res_d15}" "0" "15 subdirectories accepted (${err_d15})")
cp_json_assert_eq("${out_d15}" "21" "15 subdirectories file count"
  "copy" "file_count")
cp_assert_published("${base}/copy-dirs-15" "15 subdirectories")
file(MAKE_DIRECTORY "${base}/budget-dirs/s15")
file(WRITE "${base}/budget-dirs/s15/f.txt" "x\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_d16 err_d16 res_d16
  roundtrip "${base}/budget-dirs" --copy "${base}/copy-dirs-16")
cp_assert_eq("${res_d16}" "0" "16 subdirectories accepted (${err_d16})")
cp_json_assert_eq("${out_d16}" "22" "16 subdirectories file count"
  "copy" "file_count")
cp_assert_published("${base}/copy-dirs-16" "16 subdirectories")
cp_snapshot("${base}/budget-dirs" d16_before)
file(MAKE_DIRECTORY "${base}/budget-dirs/s16")
file(WRITE "${base}/budget-dirs/s16/f.txt" "x\n")
cp_snapshot("${base}/budget-dirs" d17_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_d17 err_d17 res_d17
  roundtrip "${base}/budget-dirs" --copy "${base}/copy-dirs-17")
cp_expect_error("${res_d17}" "${out_d17}" "2" "invalid_input" "limit_exceeded"
  "17 subdirectories refused")
cp_assert_empty_stderr("${err_d17}" "17 subdirectories refused")
cp_assert_no_partial_output("${base}/copy-dirs-17" "17 subdirectories")
cp_snapshot("${base}/budget-dirs" d17_after)
cp_assert_unchanged("${d17_before}" "${d17_after}"
  "17 subdirectories source preservation")

cp_prepare_roundtrip_project("${base}/budget-depth")
set(deep "${base}/budget-depth")
foreach(i RANGE 1 8)
  set(deep "${deep}/l${i}")
  file(MAKE_DIRECTORY "${deep}")
endforeach()
file(WRITE "${deep}/leaf.txt" "x\n")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_dep8 err_dep8 res_dep8
  roundtrip "${base}/budget-depth" --copy "${base}/copy-depth-8")
cp_assert_eq("${res_dep8}" "0" "depth 8 accepted (${err_dep8})")
cp_json_assert_eq("${out_dep8}" "8" "depth 8 file count" "copy" "file_count")
cp_assert_published("${base}/copy-depth-8" "depth 8")
file(MAKE_DIRECTORY "${deep}/l9")
file(WRITE "${deep}/l9/leaf.txt" "x\n")
cp_snapshot("${base}/budget-depth" dep9_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_dep9 err_dep9 res_dep9
  roundtrip "${base}/budget-depth" --copy "${base}/copy-depth-9")
cp_expect_error("${res_dep9}" "${out_dep9}" "2" "invalid_input" "limit_exceeded"
  "depth 9 refused")
cp_assert_no_partial_output("${base}/copy-depth-9" "depth 9")
cp_snapshot("${base}/budget-depth" dep9_after)
cp_assert_unchanged("${dep9_before}" "${dep9_after}" "depth 9 source preservation")

cp_prepare_roundtrip_project("${base}/budget-files")
foreach(dir RANGE 1 3)
  file(MAKE_DIRECTORY "${base}/budget-files/many${dir}")
  foreach(i RANGE 1 83)
    file(WRITE "${base}/budget-files/many${dir}/f${i}.txt" "")
  endforeach()
endforeach()
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f256 err_f256 res_f256
  roundtrip "${base}/budget-files" --copy "${base}/copy-files-256")
cp_assert_eq("${res_f256}" "0" "256 files accepted (${err_f256})")
cp_json_assert_eq("${out_f256}" "256" "256 files count" "copy" "file_count")
cp_assert_published("${base}/copy-files-256" "256 files")
file(WRITE "${base}/budget-files/many3/extra.txt" "")
cp_snapshot("${base}/budget-files" f257_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f257 err_f257 res_f257
  roundtrip "${base}/budget-files" --copy "${base}/copy-files-257")
cp_expect_error("${res_f257}" "${out_f257}" "2" "invalid_input" "limit_exceeded"
  "257 files refused")
cp_assert_no_partial_output("${base}/copy-files-257" "257 files")
cp_snapshot("${base}/budget-files" f257_after)
cp_assert_unchanged("${f257_before}" "${f257_after}"
  "257 files source preservation")

cp_prepare_roundtrip_project("${base}/budget-file-size")
string(REPEAT "A" 1048576 size_chunk)
foreach(i RANGE 1 16)
  file(APPEND "${base}/budget-file-size/exact-16m.bin" "${size_chunk}")
endforeach()
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f8m err_f8m res_f8m
  roundtrip "${base}/budget-file-size" --copy "${base}/copy-file-16m")
cp_assert_eq("${res_f8m}" "0" "16 MiB file accepted (${err_f8m})")
cp_json_assert_eq("${out_f8m}" "8" "16 MiB file count" "copy" "file_count")
cp_assert_published("${base}/copy-file-16m" "16 MiB file")
file(APPEND "${base}/budget-file-size/exact-16m.bin" "X")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f8m1 err_f8m1 res_f8m1
  roundtrip "${base}/budget-file-size" --copy "${base}/copy-file-16m-over")
cp_expect_error("${res_f8m1}" "${out_f8m1}" "2" "invalid_input" "limit_exceeded"
  "16 MiB plus one byte refused")
cp_assert_no_partial_output("${base}/copy-file-16m-over" "16 MiB plus one byte")

function(cp_write_repeat_bytes path total)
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

cp_prepare_roundtrip_project("${base}/budget-total")
foreach(name big-1.bin big-2.bin big-3.bin)
  cp_write_repeat_bytes("${base}/budget-total/${name}" 16777216)
endforeach()
file(GLOB_RECURSE total_entries LIST_DIRECTORIES false RELATIVE
  "${base}/budget-total" "${base}/budget-total/*")
set(total_used 0)
foreach(rel IN LISTS total_entries)
  file(SIZE "${base}/budget-total/${rel}" entry_size)
  math(EXPR total_used "${total_used}+${entry_size}")
endforeach()
math(EXPR total_remaining "67108864-${total_used}")
if(total_remaining LESS_EQUAL 0 OR total_remaining GREATER 16777216)
  message(FATAL_ERROR "64 MiB fixture remainder is out of range: ${total_remaining}")
endif()
cp_write_repeat_bytes("${base}/budget-total/adjust.bin" "${total_remaining}")
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f32m err_f32m res_f32m
  roundtrip "${base}/budget-total" --copy "${base}/copy-total-64m")
cp_assert_eq("${res_f32m}" "0" "64 MiB total accepted (${err_f32m})")
cp_json_assert_eq("${out_f32m}" "11" "64 MiB total file count" "copy" "file_count")
cp_assert_published("${base}/copy-total-64m" "64 MiB total")
file(APPEND "${base}/budget-total/adjust.bin" "X")
cp_snapshot("${base}/budget-total" total_over_before)
cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_f32m1 err_f32m1 res_f32m1
  roundtrip "${base}/budget-total" --copy "${base}/copy-total-64m-over")
cp_expect_error("${res_f32m1}" "${out_f32m1}" "2" "invalid_input" "limit_exceeded"
  "64 MiB plus one byte refused")
cp_assert_no_partial_output("${base}/copy-total-64m-over" "64 MiB plus one byte")
cp_snapshot("${base}/budget-total" total_over_after)
cp_assert_unchanged("${total_over_before}" "${total_over_after}"
  "64 MiB plus one byte source preservation")

# Cover CLI usage errors and POSIX platform error paths through the installed
# CLI so the hosted coverage gate observes the branches users can reach.
cp_prepare_roundtrip_project("${base}/cov-project")
cp_run("${base}/cwd" out_u1 err_u1 res_u1
  "${CLI}" roundtrip "${base}/cov-project" --copy)
cp_expect_error("${res_u1}" "${out_u1}" "2" "invalid_input" "usage"
  "missing option value")
cp_run("${base}/cwd" out_u2 err_u2 res_u2
  "${CLI}" roundtrip "${base}/cov-project" --copy "${base}/cov-dest-u2"
  --copy "${base}/cov-dest-u2b")
cp_expect_error("${res_u2}" "${out_u2}" "2" "invalid_input" "usage"
  "duplicate copy option")
cp_run("${base}/cwd" out_u3 err_u3 res_u3
  "${CLI}" roundtrip "${base}/cov-project" --copy "${base}/cov-dest-u3"
  --toolchain-only --toolchain-only)
cp_expect_error("${res_u3}" "${out_u3}" "2" "invalid_input" "usage"
  "duplicate mode option")
cp_run("${base}/cwd" out_u4 err_u4 res_u4
  "${CLI}" roundtrip "${base}/cov-project" --copy "${base}/cov-dest-u4"
  --unknown)
cp_expect_error("${res_u4}" "${out_u4}" "2" "invalid_input" "usage"
  "unknown option")
cp_run("${base}/cwd" out_u5 err_u5 res_u5
  "${CLI}" roundtrip "${base}/cov-project" --copy "${base}/cov-dest-u5"
  --edit-sheet power.kicad_sch)
cp_expect_error("${res_u5}" "${out_u5}" "2" "invalid_input" "usage"
  "partial edit options")
cp_run("${base}/cwd" out_u6 err_u6 res_u6
  "${CLI}" roundtrip "${base}/cov-project" "${base}/cov-project"
  --copy "${base}/cov-dest-u6")
cp_expect_error("${res_u6}" "${out_u6}" "2" "invalid_input" "usage"
  "duplicate project path")
cp_run("${base}/cwd" out_u7 err_u7 res_u7
  "${CLI}" inspect --part R1)
cp_expect_error("${res_u7}" "${out_u7}" "2" "invalid_input" "usage"
  "inspect missing project path")
cp_run("${base}/cwd" out_u8 err_u8 res_u8
  "${CLI}" roundtrip "${base}/cov-project" --copy --convert)
cp_expect_error("${res_u8}" "${out_u8}" "2" "invalid_input" "usage"
  "option followed by option")

if(NOT WIN32)
  execute_process(COMMAND id -u OUTPUT_VARIABLE cov_uid
    OUTPUT_STRIP_TRAILING_WHITESPACE)
  set(cov_nonroot TRUE)
  if(cov_uid STREQUAL "0")
    set(cov_nonroot FALSE)
  endif()

  # PATH edge values must not disturb explicit selection.
  string(REPEAT "x" 1100 cov_long_path)
  foreach(path_case empty weird)
    if(path_case STREQUAL "empty")
      set(cov_path_value "")
    else()
      set(cov_path_value ":${cov_long_path}::${base}/empty:")
    endif()
    cp_run("${base}/cwd" "out_cov_${path_case}" "err_cov_${path_case}" "res_cov_${path_case}"
      "${CMAKE_COMMAND}" -E env
      "PATH=${cov_path_value}"
      "ProgramFiles=${base}/empty"
      "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
      "KICAD_SHARE=${base}/stub/share/kicad"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "${CLI}" inspect "${base}/cov-project" --part R1)
    cp_assert_eq("${res_cov_${path_case}}" "0" "PATH edge inspect exit (${err_cov_${path_case}})")
    cp_json_assert_on("${out_cov_${path_case}}" "PATH edge inspect ok" "ok")
    cp_assert_empty_stderr("${err_cov_${path_case}}" "PATH edge inspect")
  endforeach()

  # A destination parent that is a regular file and a read-only parent.
  file(WRITE "${base}/cov-notdir" "file\n")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_nd err_nd res_nd
    roundtrip "${base}/cov-project" --copy "${base}/cov-notdir/dest")
  cp_expect_error("${res_nd}" "${out_nd}" "2" "invalid_input"
    "invalid_destination" "destination parent regular file")
  if(cov_nonroot)
    file(MAKE_DIRECTORY "${base}/cov-ro-parent")
    execute_process(COMMAND chmod 555 "${base}/cov-ro-parent")
    cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_ro err_ro res_ro
      roundtrip "${base}/cov-project" --copy "${base}/cov-ro-parent/dest")
    execute_process(COMMAND chmod 755 "${base}/cov-ro-parent")
    cp_expect_error("${res_ro}" "${out_ro}" "1" "io_error" "write_failed"
      "read-only destination parent")
  endif()

  # Nonprintable entry name in the source project.
  cp_prepare_roundtrip_project("${base}/cov-ctl-entry")
  string(ASCII 10 cov_nl)
  file(WRITE "${base}/cov-ctl-entry/bad${cov_nl}name.txt" "x\n")
  cp_run_stub("${base}/stub" "${base}/empty" "${base}/cwd" out_ctl err_ctl res_ctl
    roundtrip "${base}/cov-ctl-entry" --copy "${base}/cov-ctl-out")
  cp_expect_error("${res_ctl}" "${out_ctl}" "2" "invalid_input"
    "unreadable_project" "nonprintable project entry")

  # TMPDIR values that exceed the environment cap or are not a directory.
  set(cov_huge_tmp "")
  foreach(i RANGE 1 12)
    string(APPEND cov_huge_tmp "${cov_long_path}")
  endforeach()
  cp_run("${base}/cwd" out_tmp err_tmp res_tmp
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "TMPDIR=${cov_huge_tmp}"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/cov-project" --part R1)
  cp_expect_error("${res_tmp}" "${out_tmp}" "5" "external_tool_failure"
    "probe_failed" "oversized TMPDIR")
  file(WRITE "${base}/cov-tmp-file" "not a directory\n")
  cp_run("${base}/cwd" out_tmf err_tmf res_tmf
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "TMPDIR=${base}/cov-tmp-file"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/cov-project" --part R1)
  cp_expect_error("${res_tmf}" "${out_tmf}" "5" "external_tool_failure"
    "probe_failed" "file TMPDIR")

  # Non-executable and signal-terminated explicit tools.
  file(WRITE "${base}/cov-noexec" "not executable\n")
  execute_process(COMMAND chmod 644 "${base}/cov-noexec")
  cp_run("${base}/cwd" out_ne err_ne res_ne
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/cov-noexec"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/cov-project" --part R1)
  cp_expect_error("${res_ne}" "${out_ne}" "5" "external_tool_failure"
    "probe_failed" "non-executable tool")
  file(MAKE_DIRECTORY "${base}/cov-kill/bin" "${base}/cov-kill/share/kicad")
  file(WRITE "${base}/cov-kill/bin/kicad-cli" "#!/bin/sh\nkill -9 $$\n")
  execute_process(COMMAND chmod 755 "${base}/cov-kill/bin/kicad-cli")
  cp_run("${base}/cwd" out_kl err_kl res_kl
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/cov-kill/bin/kicad-cli"
    "KICAD_SHARE=${base}/cov-kill/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/cov-project" --part R1)
  cp_expect_error("${res_kl}" "${out_kl}" "5" "external_tool_failure"
    "probe_failed" "signal-terminated tool")

  if(UNIX AND NOT APPLE)
    set(cov_long_tmp "${base}/long-tmp")
    string(LENGTH "${cov_long_tmp}" cov_len)
    while(cov_len LESS 1015)
      math(EXPR cov_left "1015 - ${cov_len}")
      if(cov_left GREATER 200)
        set(cov_piece_len 200)
      else()
        math(EXPR cov_piece_len "${cov_left} - 1")
      endif()
      if(cov_piece_len LESS 1)
        set(cov_piece_len 1)
      endif()
      string(REPEAT "d" ${cov_piece_len} cov_piece)
      string(APPEND cov_long_tmp "/${cov_piece}")
      string(LENGTH "${cov_long_tmp}" cov_len)
    endwhile()
    file(MAKE_DIRECTORY "${cov_long_tmp}")
    cp_run("${base}/cwd" out_lt err_lt res_lt
      "${CMAKE_COMMAND}" -E env
      "PATH=${base}/empty"
      "ProgramFiles=${base}/empty"
      "TMPDIR=${cov_long_tmp}"
      "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
      "KICAD_SHARE=${base}/stub/share/kicad"
      "COPPERLINE_KICAD_TIMEOUT_MS="
      "${CLI}" inspect "${base}/cov-project" --part R1)
    cp_expect_error("${res_lt}" "${out_lt}" "5" "external_tool_failure"
      "probe_failed" "long TMPDIR")
    file(REMOVE_RECURSE "${cov_long_tmp}")
  endif()

  cp_run("${base}/cwd" out_cov_missing_tmp err_cov_missing_tmp
      res_cov_missing_tmp
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "TMPDIR=${base}/missing-tmpdir"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/cov-project" --part R1)
  cp_expect_error("${res_cov_missing_tmp}" "${out_cov_missing_tmp}" "5"
    "external_tool_failure" "probe_failed" "missing TMPDIR")

  cp_run("${base}/cwd" out_cov_rel_tmp err_cov_rel_tmp res_cov_rel_tmp
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "TMPDIR=relative-tmp"
    "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" inspect "${base}/cov-project" --part R1)
  cp_assert_eq("${res_cov_rel_tmp}" "0"
    "relative TMPDIR inspect exit (${err_cov_rel_tmp})")
  cp_json_assert_on("${out_cov_rel_tmp}" "relative TMPDIR inspect ok" "ok")
  cp_assert_empty_stderr("${err_cov_rel_tmp}" "relative TMPDIR inspect")
endif()

message(STATUS "PASS installed_roundtrip_synthetic")
