# Shared steps of the installed schematic cases.
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)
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

function(cp_schem_edit file from to)
  file(READ "${file}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file} has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  file(WRITE "${file}" "${text}")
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
