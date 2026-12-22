# Add a KiCad board format with one data file to an existing build, and read a
# board in that format. This is the procedure in docs/kicad-board-format.md: the
# format is read-only first, and gets its writer as the last step. No C source
# changes, and every step after the first configuration is only a build.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
foreach(required SOURCE_DIR C_COMPILER WORK FIXTURES)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
# All jobs of the hosted workflow build with Ninja.
find_program(NINJA_EXE ninja)
if(NOT NINJA_EXE)
  message(FATAL_ERROR "installed_board_new_format requires ninja")
endif()

set(base "${WORK}/board-new-format")
cp_make_empty("${base}")
cp_make_empty("${base}/formats")
cp_make_empty("${base}/cwd")
file(GLOB format_files "${SOURCE_DIR}/profiles/kicad-*-board.json")
file(COPY ${format_files} DESTINATION "${base}/formats")

function(cp_build_step label)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 240)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${label} failed (${result}):\n${output}\n${error}")
  endif()
endfunction()
macro(cp_build_only label)
  cp_build_step("The build after ${label}"
    "${CMAKE_COMMAND}" --build "${base}/build" --target copperline)
endmacro()
cp_build_step("The configuration with the old formats"
  "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${base}/build" -G Ninja
  "-DCMAKE_C_COMPILER=${C_COMPILER}" -DCMAKE_BUILD_TYPE=Release
  -DBUILD_TESTING=OFF -DCOPPERLINE_REAL_KICAD_TESTS=OFF
  "-DCOPPERLINE_BOARD_FORMATS_DIR=${base}/formats")
cp_build_only("the first configuration")
set(NEW_CLI "${base}/build/copperline${EXE_SUFFIX}")

# A board of the new version, with its new items: a list, a word, a list
# without a name and an empty list.
set(segment "11111111-aaaa-4aaa-8aaa-000000000001")
file(READ "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb" board)
string(REGEX REPLACE "\\(version [0-9]+\\)" "(version 29990101)" board "${board}")
string(REGEX REPLACE "\\(generator_version \"[^\"]*\"\\)" "(generator_version \"99.0\")" board "${board}")
set(new_item "(teardrop_rule automatic (uuid \"99999999-0000-4000-8000-000000000001\") () ((xy 1 2) (xy 3 4)))")
string(REGEX REPLACE "\\)[\r\n]*$" "\t${new_item}\n)\n" board "${board}")
file(WRITE "${base}/new.kicad_pcb" "${board}")

# Before the data file exists, the program names the limit.
macro(cp_expect_no_format label)
  cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${base}/new.kicad_pcb")
  cp_expect_error("${res}" "${out}" 4 unsupported_format board_format_newer "${label}")
endmacro()
cp_expect_no_format("a new format without its data")

# The data for the new version comes from a supported format. It has a new number
# and version, one more list and word, and no writer. The changes set fields by
# name, so they do not depend on the values or the layout of the supported data.
function(cp_new_format source out)
  set(json "${source}")
  string(JSON root GET "${json}" "root")
  foreach(change "profile_id=\"kicad-99\"" "kicad=\"99\"" "format=29990101" "writers=[]")
    string(REGEX MATCH "^([a-z_]+)=(.*)$" matched "${change}")
    set(field "${CMAKE_MATCH_1}")
    set(value "${CMAKE_MATCH_2}")
    # GET stops the test if the field does not exist.
    string(JSON old GET "${json}" "${field}")
    string(JSON json SET "${json}" "${field}" "${value}")
  endforeach()
  string(JSON end LENGTH "${json}" "counts")
  string(JSON json SET "${json}" "counts" ${end} "\"${root}/teardrop_rule\"")
  string(JSON end LENGTH "${json}" "contexts")
  set(root_index -1)
  math(EXPR last "${end}-1")
  foreach(index RANGE 0 ${last})
    string(JSON name GET "${json}" "contexts" ${index} "name")
    if("${name}" STREQUAL "${root}")
      set(root_index ${index})
      break()
    endif()
  endforeach()
  if(root_index EQUAL -1)
    message(FATAL_ERROR "The format data has no context with the name ${root}")
  endif()
  string(JSON json SET "${json}" "contexts" ${end}
    "{\"name\": \"teardrop_rule\", \"lists\": [\"*none:pts\", \"uuid\"], \"words\": [\"automatic\"]}")
  string(JSON end LENGTH "${json}" "contexts" ${root_index} "lists")
  string(JSON json SET "${json}" "contexts" ${root_index} "lists" ${end} "\"teardrop_rule\"")
  set(${out} "${json}" PARENT_SCOPE)
endfunction()

file(READ "${SOURCE_DIR}/profiles/kicad-10-board.json" supported)
cp_new_format("${supported}" format)

# Property: a patch of the supported data that changes only a value, for example
# one more tested version in "writers", gives the same data for the new version.
foreach(patch
    "writers=[ {\"generator\": \"pcbnew\", \"versions\": [\"10.0\", \"10.1\"]} ]"
    "writers=[ {\"generator\": \"pcbnew\", \"versions\": [\"10.1\"]}, {\"generator\": \"other\", \"versions\": [\"1\"]} ]"
    "writers=[]" "profile_id=\"kicad-10a\"" "kicad=\"10.1\"" "format=20260207")
  string(REGEX MATCH "^([a-z_]+)=(.*)$" matched "${patch}")
  string(JSON patched SET "${supported}" "${CMAKE_MATCH_1}" "${CMAKE_MATCH_2}")
  cp_new_format("${patched}" patched_format)
  if(NOT "${patched_format}" STREQUAL "${format}")
    message(FATAL_ERROR "The new format depends on a value of the supported data: ${patch}")
  endif()
endforeach()
file(WRITE "${base}/formats/kicad-99-board.json" "${format}")

cp_build_only("a new format file")

# The new format is read-only.
macro(cp_expect_new_format)
  cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${base}/new.kicad_pcb")
  cp_assert_eq("${res}" "0" "read a board in the new format (${err}${out})")
  cp_json_assert_eq("${out}" "29990101" "new format number" "board" "format")
  cp_json_assert_eq("${out}" "kicad-99" "new profile" "board" "profile")
  cp_json_assert_eq("${out}" "99" "new KiCad version" "board" "kicad")
  cp_json_assert_eq("${out}" "1" "count of the new object" "counts" "teardrop_rule")
endmacro()
cp_expect_new_format()
cp_json_assert_on("${out}" "a format without a writer is read-only" "board" "read_only")
cp_json_assert_match("${out}" "only read this board format" "read-only reason"
  "board" "read_only_reason")
cp_run("${base}/cwd" out err res "${NEW_CLI}" roundtrip "${base}/new.kicad_pcb"
  --copy "${base}/new-copy.kicad_pcb")
cp_assert_eq("${res}" "0" "copy a board in the new format (${err}${out})")
cp_json_assert_on("${out}" "the copy report says read only" "board" "read_only")
cp_assert_file_equal("${base}/new.kicad_pcb" "${base}/new-copy.kicad_pcb" "new format copy")
macro(cp_edit_new)
  cp_run("${base}/cwd" out err res "${NEW_CLI}" roundtrip "${base}/new.kicad_pcb"
    --copy "${base}/new-edit.kicad_pcb" --edit-track "${segment}" --edit-width 0.3)
endmacro()
cp_edit_new()
cp_expect_error("${res}" "${out}" 4 unsupported_scope read_only_board
  "an edit in a format without a writer")
cp_json_assert_match("${out}" "^Copperline can only read this board format" "read-only error"
  "error" "message")
cp_assert_no_partial_output("${base}/new-edit.kicad_pcb" "an edit in a format without a writer")

# An older board is converted to the newest format that can be edited.
file(WRITE "${base}/older.kicad_pcb" "(kicad_pcb (version 20240108) (generator \"pcbnew\"))\n")
cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${base}/older.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format board_format_older "an older board")
cp_json_assert_match("${out}" "newest format that Copperline reads is 29990101 \\(KiCad 99\\)"
  "the newest format" "error" "message")
cp_newest_board_format("${base}/formats" newest newest_kicad upgrade_kicad)
cp_assert_eq("${newest_kicad}" "99" "the newest format in the data")
cp_json_assert_match("${out}" "--force <copy>' with KiCad ${upgrade_kicad} " "the format for an upgrade"
  "error" "recovery")

# The old version keeps its own rules in the same program.
set(old "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb")
cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${old}")
cp_assert_eq("${res}" "0" "read a board in the old format (${err}${out})")
cp_json_assert_eq("${out}" "kicad-10" "old profile" "board" "profile")
cp_json_assert_off("${out}" "the old writer can be edited" "board" "read_only")
string(JSON old_number GET "${supported}" "format")
string(REPLACE "(version 29990101)" "(version ${old_number})" board "${board}")
file(WRITE "${base}/mixed.kicad_pcb" "${board}")
cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${base}/mixed.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format unknown_board_items
  "a new item in the old format")
cp_json_assert_eq("${out}" "kicad_pcb/teardrop_rule" "the new item is unknown"
  "unknown_items" "items" 0 "path")

# The last step: add the writer. The same board can then be edited.
string(JSON changed SET "${format}" "writers"
  "[ {\"generator\": \"pcbnew\", \"versions\": [\"99.0\"]} ]")
file(WRITE "${base}/formats/kicad-99-board.json" "${changed}")
cp_build_only("a changed format file")
cp_expect_new_format()
cp_json_assert_off("${out}" "the new writer can be edited" "board" "read_only")
cp_edit_new()
cp_assert_eq("${res}" "0" "edit a board in the new format (${err}${out})")
cp_board_with_width("${base}/new.kicad_pcb" segment "${segment}" 0.25 0.3 expected)
file(READ "${base}/new-edit.kicad_pcb" got)
if(NOT "${got}" STREQUAL "${expected}")
  message(FATAL_ERROR "The edit in the new format changed other bytes")
endif()

# A removed file also needs only a build.
file(REMOVE "${base}/formats/kicad-99-board.json")
cp_build_only("a removed format file")
cp_expect_no_format("a removed format")
cp_run("${base}/cwd" out err res "${CLI}" inspect "${base}/new.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format board_format_newer
  "the installed program has only its own formats")
message(STATUS "PASS installed_board_new_format")
