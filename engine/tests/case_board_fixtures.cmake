# Compare every board format file with the board fixtures of its profile. The
# boards in fixtures/boards/<profile_id>/current must use every entry that is
# not legacy. The boards in .../legacy must use every legacy entry.
cmake_policy(SET CMP0054 NEW)
foreach(required GRAMMAR_EXE FORMATS_DIR FIXTURES WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()

file(GLOB formats "${FORMATS_DIR}/kicad-*-board.json")
list(SORT formats)
set(profiles "")
foreach(format_file IN LISTS formats)
  file(READ "${format_file}" json)
  string(JSON number GET "${json}" "format")
  string(JSON profile GET "${json}" "profile_id")
  list(APPEND profiles "${profile}")
  file(GLOB current "${FIXTURES}/boards/${profile}/current/*.kicad_pcb")
  file(GLOB legacy "${FIXTURES}/boards/${profile}/legacy/*.kicad_pcb")
  if("${current}" STREQUAL "")
    message(FATAL_ERROR "The board format ${number} has no fixture in fixtures/boards/${profile}/current")
  endif()
  execute_process(COMMAND "${GRAMMAR_EXE}" "${number}" ${current} --legacy ${legacy}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "The fixtures of ${profile} do not cover its format (${result}):\n${output}${error}")
  endif()
  message(STATUS "${profile}: ${output}")

  # The comparison itself must find an entry without a fixture.
  list(GET current 0 one_board)
  execute_process(COMMAND "${GRAMMAR_EXE}" "${number}" "${one_board}"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT "${result}" STREQUAL "1" OR NOT "${output}" MATCHES "FAIL no legacy fixture has the")
    message(FATAL_ERROR "An entry without a fixture was not reported (${result})")
  endif()

  # It must also name a list that KiCad skips and that has no rule of its own.
  file(READ "${one_board}" text)
  string(REGEX REPLACE "(\n\t\\(general)\n" "\\1\n\t\t(new_item 1)\n" changed "${text}")
  file(WRITE "${WORK}/board-new-item.kicad_pcb" "${changed}")
  execute_process(COMMAND "${GRAMMAR_EXE}" "${number}" "${WORK}/board-new-item.kicad_pcb"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT "${result}" STREQUAL "1"
     OR NOT "${output}" MATCHES "no rule has the name of kicad_pcb/general/new_item line")
    message(FATAL_ERROR "A list without a rule of its own was not named (${result}): ${output}")
  endif()
endforeach()
if("${profiles}" STREQUAL "")
  message(FATAL_ERROR "No board format file exists in ${FORMATS_DIR}")
endif()

file(GLOB directories RELATIVE "${FIXTURES}/boards" "${FIXTURES}/boards/*")
foreach(directory IN LISTS directories)
  list(FIND profiles "${directory}" position)
  if(IS_DIRECTORY "${FIXTURES}/boards/${directory}" AND position EQUAL -1)
    message(FATAL_ERROR "No board format file uses the fixtures in ${directory}")
  endif()
endforeach()
message(STATUS "PASS unit_board_fixtures")
