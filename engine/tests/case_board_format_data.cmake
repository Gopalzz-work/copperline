# Refuse board format data with an error in it. Each case changes one part of a
# small valid file and expects one named error. Then check that the board code
# does not name a KiCad version or a board format number.
cmake_policy(SET CMP0054 NEW)
foreach(required MODULE SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
set(base "${WORK}/board-format-data")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}/data")
file(WRITE "${base}/load.cmake" "cmake_policy(VERSION 3.22)
include(\"${MODULE}\")
copperline_load_board_formats(\"${base}/data\" formats files \"${base}/out/formats.h\")
message(STATUS \"formats=\${formats}\")
")

set(valid [=[{
  "schema": "copperline.kicad-board.v1",
  "adapter": "kicad",
  "profile_id": "synthetic-99",
  "kicad": "99",
  "format": 29990101,
  "writers": [ {"generator": "pcbnew", "versions": ["99.0"]} ],
  "root": "kicad_pcb",
  "counts": ["kicad_pcb/widget"],
  "contexts": [
    {"name": "kicad_pcb", "lists": ["generator:text", "generator_version:text", "version:size", "widget"]},
    {"name": "size", "values": ["number"], "max_values": 1, "lengths": 1},
    {"name": "text", "values": ["string"], "max_values": 1},
    {"name": "widget", "lists": ["size"], "legacy_lists": ["width:size"], "words": ["round"], "legacy_words": ["oval"]}
  ]
}
]=])

function(cp_load content out_result out_text)
  file(REMOVE_RECURSE "${base}/data")
  file(MAKE_DIRECTORY "${base}/data")
  file(WRITE "${base}/data/kicad-99-board.json" "${content}")
  if(NOT "${ARGN}" STREQUAL "")
    file(WRITE "${base}/data/kicad-98-board.json" "${ARGN}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -P "${base}/load.cmake"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  # CMake wraps long messages.
  string(REGEX REPLACE "[ \n]+" " " text "${output} ${error}")
  set(${out_result} "${result}" PARENT_SCOPE)
  set(${out_text} "${text}" PARENT_SCOPE)
endfunction()

function(cp_expect_data_error code content)
  cp_load("${content}" result text ${ARGN})
  if("${result}" STREQUAL "0" OR NOT "${text}" MATCHES "Board format error \\(${code}\\)")
    message(FATAL_ERROR "Expected the error ${code}, got (${result}): ${text}")
  endif()
endfunction()

function(cp_expect_change code from to)
  string(REPLACE "${from}" "${to}" content "${valid}")
  if("${content}" STREQUAL "${valid}")
    message(FATAL_ERROR "The test data for ${code} did not change: ${from}")
  endif()
  cp_expect_data_error("${code}" "${content}")
endfunction()

cp_load("${valid}" result text)
if(NOT "${result}" STREQUAL "0" OR NOT "${text}" MATCHES "formats=29990101")
  message(FATAL_ERROR "The valid data was refused (${result}): ${text}")
endif()
file(READ "${base}/out/formats.h" header)
foreach(expected "\"round\", 0U, CP_BOARD_NOT_COUNTED, false" "\"oval\", 0U, CP_BOARD_NOT_COUNTED, true"
    "\"widget\", 3U, 0U, false" "\"width\", 1U, CP_BOARD_NOT_COUNTED, true")
  string(FIND "${header}" "${expected}" position)
  if(position EQUAL -1)
    message(FATAL_ERROR "The generated table does not have the row ${expected}\n${header}")
  endif()
endforeach()

cp_expect_data_error(invalid_json "{")
cp_expect_data_error(invalid_json "[]")
cp_expect_change(wrong_schema "kicad-board.v1" "kicad-board.v2")
cp_expect_change(wrong_schema "\"adapter\": \"kicad\"" "\"adapter\": \"other\"")
cp_expect_change(missing_field "\"root\": \"kicad_pcb\"," "")
cp_expect_change(wrong_type "\"kicad\": \"99\"" "\"kicad\": 99")
cp_expect_change(wrong_type "\"words\": [\"round\"]" "\"identity\": 1")
cp_expect_change(unknown_field "\"root\":" "\"roots\": 1, \"root\":")
cp_expect_change(unknown_field "\"legacy_words\":" "\"old_words\":")
cp_expect_change(invalid_profile "synthetic-99" "synthetic 99")
cp_expect_change(invalid_profile "\"kicad\": \"99\"" "\"kicad\": \"99 beta\"")
cp_expect_change(invalid_format "29990101" "299901")
cp_expect_change(invalid_writers "[ {\"generator\": \"pcbnew\", \"versions\": [\"99.0\"]} ]" "[]")
cp_expect_change(invalid_writers "[ {\"generator\": \"pcbnew\", \"versions\": [\"99.0\"]} ]" "[1]")
cp_expect_change(invalid_writers "[\"99.0\"]" "[]")
cp_expect_change(invalid_writers "\"pcbnew\"" "\"p\\\"cb\"")
cp_expect_change(invalid_counts "[\"kicad_pcb/widget\"]" "[]")
cp_expect_change(invalid_counts "[\"kicad_pcb/widget\"]" "[\"kicad_pcb/gadget\"]")
cp_expect_change(invalid_entry "[\"round\"]" "[\"ro und\"]")
cp_expect_change(invalid_entry "[\"round\"]" "[1]")
cp_expect_change(invalid_entry "[\"round\"]" "\"round\"")
cp_expect_change(invalid_entry "\"lists\": [\"size\"]" "\"lists\": [\"*thing:size\"]")
cp_expect_change(duplicate_entry "[\"round\"]" "[\"round\", \"oval\"]")
cp_expect_change(duplicate_entry "\"width:size\"" "\"size:text\"")
cp_expect_change(invalid_max_values "\"values\": [\"string\"], " "")
cp_expect_change(invalid_max_values "\"max_values\": 1}" "\"max_values\": 0}")
cp_expect_change(invalid_lengths "\"lengths\": 1" "\"lengths\": 10")
cp_expect_change(invalid_lengths "[\"string\"], \"max_values\": 1" "[\"string\"], \"lengths\": 1")
cp_expect_change(invalid_context "\"name\": \"widget\"" "\"name\": \"Widget\"")
cp_expect_change(duplicate_context "\"name\": \"widget\"" "\"name\": \"text\"")
cp_expect_change(unknown_context "\"width:size\"" "\"width:length\"")
cp_expect_change(unknown_context "\"root\": \"kicad_pcb\"" "\"root\": \"kicad_mod\"")
cp_expect_change(unused_context "    {\"name\": \"text\"," "    {\"name\": \"spare\"},\n    {\"name\": \"text\",")
string(REPEAT " " 262144 padding)
cp_expect_data_error(file_too_large "${valid}${padding}")
cp_expect_data_error(duplicate_format "${valid}" "${valid}")
file(REMOVE_RECURSE "${base}/data")
file(MAKE_DIRECTORY "${base}/data")
execute_process(COMMAND "${CMAKE_COMMAND}" -P "${base}/load.cmake"
  RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
if("${result}" STREQUAL "0" OR NOT "${error}" MATCHES "\\(no_formats\\)")
  message(FATAL_ERROR "An empty format directory was accepted: ${error}")
endif()

# A new KiCad version must not need a change in this code.
set(version_pattern "[^0-9A-Fa-f]20[0-9][0-9][01][0-9][0-3][0-9][^0-9]|[Kk]i[Cc]ad[ _-]?[0-9]|\"[0-9]+\\.[0-9]+(\\.[0-9]+)?\"")
foreach(sample "= 20260206;" "KiCad 10 " "kicad-11" "\"10.0\"" "\"10.0.8\"")
  if(NOT "${sample}" MATCHES "${version_pattern}")
    message(FATAL_ERROR "The version pattern does not find '${sample}'")
  endif()
endforeach()
file(GLOB sources "${SOURCE_DIR}/engine/src/board*.c" "${SOURCE_DIR}/engine/src/board*.h")
list(LENGTH sources source_count)
if(source_count LESS 16)
  message(FATAL_ERROR "Only ${source_count} board source files were found")
endif()
list(APPEND sources "${MODULE}")
foreach(source IN LISTS sources)
  file(READ "${source}" text)
  if("${text}" MATCHES "${version_pattern}")
    message(FATAL_ERROR "${source} names a KiCad version or format: '${CMAKE_MATCH_0}'. Put it in the board format data.")
  endif()
endforeach()
message(STATUS "PASS unit_board_format_data")
