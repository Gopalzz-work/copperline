# Add a KiCad board format with one data file, build the engine, and read a
# board in that format. This is the procedure in docs/kicad-board-format.md.
# No C source changes.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
foreach(required SOURCE_DIR C_COMPILER WORK FIXTURES)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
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

# The newest supported format, with a new number, version, list and word.
file(READ "${SOURCE_DIR}/profiles/kicad-10-board.json" format)
foreach(change
    "\"profile_id\": \"kicad-10\"=>\"profile_id\": \"kicad-99\""
    "\"kicad\": \"10\"=>\"kicad\": \"99\""
    "\"format\": 20260206=>\"format\": 29990101"
    "\"versions\": [\"10.0\"]=>\"versions\": [\"99.0\"]"
    "\"kicad_pcb/generated\",=>\"kicad_pcb/generated\", \"kicad_pcb/teardrop_rule\","
    "\"contexts\": [=>\"contexts\": [\n    {\"name\": \"teardrop_rule\", \"lists\": [\"uuid\"], \"words\": [\"automatic\"]},"
    "{\"name\": \"kicad_pcb\",\n     \"lists\": [=>{\"name\": \"kicad_pcb\",\n     \"lists\": [\"teardrop_rule\", ")
  string(FIND "${change}" "=>" position)
  string(SUBSTRING "${change}" 0 ${position} from)
  math(EXPR position "${position}+2")
  string(SUBSTRING "${change}" ${position} -1 to)
  string(REPLACE "${from}" "${to}" changed "${format}")
  if("${changed}" STREQUAL "${format}")
    message(FATAL_ERROR "The format file does not have the expected text: ${from}")
  endif()
  set(format "${changed}")
endforeach()
file(WRITE "${base}/formats/kicad-99-board.json" "${format}")

function(cp_build_step label)
  execute_process(COMMAND ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 240)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "${label} failed (${result}):\n${output}\n${error}")
  endif()
endfunction()
cp_build_step("The configuration with a new format"
  "${CMAKE_COMMAND}" -S "${SOURCE_DIR}" -B "${base}/build" -G Ninja
  "-DCMAKE_C_COMPILER=${C_COMPILER}" -DCMAKE_BUILD_TYPE=Release
  -DBUILD_TESTING=OFF -DCOPPERLINE_REAL_KICAD_TESTS=OFF
  "-DCOPPERLINE_BOARD_FORMATS_DIR=${base}/formats")
cp_build_step("The build with a new format"
  "${CMAKE_COMMAND}" --build "${base}/build" --target copperline)
set(NEW_CLI "${base}/build/copperline${EXE_SUFFIX}")

# A board of the new version, with its new items.
file(READ "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb" board)
string(REPLACE "(version 20260206)" "(version 29990101)" board "${board}")
string(REPLACE "(generator_version \"10.0\")" "(generator_version \"99.0\")" board "${board}")
set(new_item "(teardrop_rule automatic (uuid \"99999999-0000-4000-8000-000000000001\"))")
string(REGEX REPLACE "\\)[\r\n]*$" "\t${new_item}\n)\n" board "${board}")
file(WRITE "${base}/new.kicad_pcb" "${board}")
cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${base}/new.kicad_pcb")
cp_assert_eq("${res}" "0" "read a board in the new format (${err}${out})")
cp_json_assert_eq("${out}" "29990101" "new format number" "board" "format")
cp_json_assert_eq("${out}" "kicad-99" "new profile" "board" "profile")
cp_json_assert_eq("${out}" "99" "new KiCad version" "board" "kicad")
cp_json_assert_off("${out}" "the new writer can be edited" "board" "read_only")
cp_json_assert_eq("${out}" "1" "count of the new object" "counts" "teardrop_rule")
cp_run("${base}/cwd" out err res "${NEW_CLI}" roundtrip "${base}/new.kicad_pcb"
  --copy "${base}/new-copy.kicad_pcb")
cp_assert_eq("${res}" "0" "copy a board in the new format (${err}${out})")
cp_assert_file_equal("${base}/new.kicad_pcb" "${base}/new-copy.kicad_pcb" "new format copy")

# The old version keeps its own rules in the same program.
set(old "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb")
cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${old}")
cp_assert_eq("${res}" "0" "read a board in the old format (${err}${out})")
cp_json_assert_eq("${out}" "kicad-10" "old profile" "board" "profile")
string(REPLACE "(version 29990101)" "(version 20260206)" board "${board}")
file(WRITE "${base}/mixed.kicad_pcb" "${board}")
cp_run("${base}/cwd" out err res "${NEW_CLI}" inspect "${base}/mixed.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format unknown_board_items
  "a new item in the old format")
cp_json_assert_eq("${out}" "kicad_pcb/teardrop_rule" "the new item is unknown"
  "unknown_items" "items" 0 "path")

# Without the data file, the installed program names the limit.
cp_run("${base}/cwd" out err res "${CLI}" inspect "${base}/new.kicad_pcb")
cp_expect_error("${res}" "${out}" 4 unsupported_format board_format_newer
  "a new format without its data")
message(STATUS "PASS installed_board_new_format")
