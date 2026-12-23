# Shared steps of the installed schematic cases.
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)
cmake_policy(SET CMP0053 NEW)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)

# Copy one plan and its inputs. FROM TO pairs edit the text of a file:
# NAME FROM TO [NAME FROM TO]...
function(cp_schem_input directory plan records)
  file(MAKE_DIRECTORY "${directory}")
  file(COPY_FILE "${FIXTURES}/schematic/${plan}.plan.json"
    "${directory}/plan.json")
  file(COPY_FILE "${FIXTURES}/circuit-json/${plan}.json"
    "${directory}/${plan}.json")
  foreach(item IN LISTS records)
    string(REPLACE "=" ";" item "${item}")
    list(GET item 0 name)
    list(GET item 1 source)
    file(COPY_FILE "${FIXTURES}/${source}" "${directory}/${name}.json")
  endforeach()
endfunction()

# Write exactly these bytes. file(WRITE) changes the line ends on Windows, and
# then a test compares other bytes than it states. STYLE is LF or CRLF. The text
# has line feeds, and the file ends with one line end. file(CONFIGURE) replaces
# @NAME@, and a recorded answer has such a text, so each @ goes in as a variable.
function(cp_schem_write file text style)
  set(cp_schem_at "@")
  # The parts are separate, so that the old rules for this file keep them.
  string(CONCAT variable "@" "cp_schem_at" "@")
  string(REPLACE "@" "${variable}" content "${text}")
  file(CONFIGURE OUTPUT "${file}" CONTENT "${content}" @ONLY NEWLINE_STYLE
    "${style}")
  if(style STREQUAL "CRLF")
    string(ASCII 13 return)
    string(REPLACE "\n" "${return}\n" text "${text}")
  endif()
  string(HEX "${text}" expected)
  file(READ "${file}" written HEX)
  if(NOT written STREQUAL expected)
    message(FATAL_ERROR "${file} does not have the bytes of the test")
  endif()
endfunction()

# Read a text with line feeds, and the style of its line ends.
function(cp_schem_read file text_out style_out)
  file(READ "${file}" text)
  string(ASCII 13 return)
  set(style LF)
  # A pattern over the whole file needs too much stack for a large sheet.
  string(FIND "${text}" "${return}\n" at)
  if(NOT at EQUAL -1)
    set(style CRLF)
  endif()
  string(REPLACE "${return}\n" "\n" text "${text}")
  set(${text_out} "${text}" PARENT_SCOPE)
  set(${style_out} "${style}" PARENT_SCOPE)
endfunction()

# Replace a text. No other byte of the file changes, but a file without a line
# end at its end gets one.
function(cp_schem_edit file from to)
  cp_schem_read("${file}" text style)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file} has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  if(NOT text MATCHES "\n$")
    string(APPEND text "\n")
  endif()
  cp_schem_write("${file}" "${text}" "${style}")
endfunction()

# The hashes of the named files must be equal in both directories.
function(cp_schem_same_files left right label)
  file(GLOB names RELATIVE "${left}" "${left}/*")
  file(GLOB others RELATIVE "${right}" "${right}/*")
  cp_assert_eq("${names}" "${others}" "${label}: files")
  foreach(name IN LISTS names)
    if(NOT IS_DIRECTORY "${left}/${name}")
      cp_assert_file_equal("${left}/${name}" "${right}/${name}"
        "${label}: ${name}")
    endif()
  endforeach()
endfunction()

# Every file has line feeds only, no absolute path of the test and no path of
# the installation.
function(cp_schem_portable directory label)
  file(GLOB files "${directory}/*")
  foreach(file IN LISTS files)
    if(IS_DIRECTORY "${file}")
      continue()
    endif()
    file(READ "${file}" hex HEX)
    string(REGEX MATCH "^([0-9a-f][0-9a-f])*0d" carriage "${hex}")
    cp_assert_eq("${carriage}" "" "${label}: line endings of ${file}")
    file(READ "${file}" text)
    foreach(path IN ITEMS "${WORK}" ${ARGN})
      string(FIND "${text}" "${path}" at)
      cp_assert_eq("${at}" "-1" "${label}: absolute path in ${file}")
    endforeach()
  endforeach()
endfunction()
