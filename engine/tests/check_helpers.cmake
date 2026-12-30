# Shared steps of the two cases with recorded answers. The case sets base.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/schematic_helpers.cmake" NO_POLICY_SCOPE)
include("${CMAKE_CURRENT_LIST_DIR}/check_units.cmake" NO_POLICY_SCOPE)
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/tmp")
set(source "${FIXTURES}/schematic-check")

# A new project and a stub with the recorded answers. A name selects the units.
function(fresh)
  if(ARGN)
    set(source "${UNITS}")
  endif()
  file(REMOVE_RECURSE "${base}/project" "${base}/target" "${base}/stub/bin/answers")
  file(COPY "${source}/project" DESTINATION "${base}")
  file(COPY "${source}/answers" DESTINATION "${base}/stub/bin")
  file(GLOB markers "${base}/stub/bin/stub-*")
  list(FILTER markers EXCLUDE REGEX "stub-(version|commit).txt$")
  if(markers)
    file(REMOVE ${markers})
  endif()
  file(TOUCH "${base}/stub/bin/stub-answers")
endfunction()

function(answer from to)
  file(COPY_FILE "${base}/stub/bin/answers/${from}"
    "${base}/stub/bin/answers/${to}")
endfunction()

# FROM TO pairs edit the text of one answer.
function(edit_answer name)
  set(pairs ${ARGN})
  while(pairs)
    list(POP_FRONT pairs from to)
    cp_schem_edit("${base}/stub/bin/answers/${name}" "${from}" "${to}")
  endwhile()
endfunction()

set(timeout "")
set(temporary "${base}/tmp")
set(path_entry "${base}/empty")
function(copperline label status)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${path_entry}" "ProgramFiles=${base}/empty" "TMPDIR=${temporary}"
    "TMP=${temporary}" "TEMP=${temporary}" "LANG=de_DE.UTF-8"
    "LANGUAGE=de" "KICAD_CLI=${base}/stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS=${timeout}" "${CLI}" ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A new entry in a directory, also one that is removed again, changes the time
# of the directory. Give the directory an old time, and look at it after the
# command. Windows has no touch command, so there the function does nothing.
function(old_directory directory)
  if(UNIX)
    execute_process(COMMAND touch -t 200001010000 "${directory}"
      RESULT_VARIABLE result)
    cp_assert_eq("${result}" "0" "old time of ${directory}")
  endif()
endfunction()
function(is_old_directory out_result directory)
  file(TIMESTAMP "${directory}" year "%Y")
  if(NOT UNIX OR year STREQUAL "2000")
    set(${out_result} ON PARENT_SCOPE)
  else()
    set(${out_result} OFF PARENT_SCOPE)
  endif()
endfunction()

# The directory for temporary files is in a project: the command is refused, and
# it makes no directory there, also not for a short time. ThreadSanitizer makes
# and removes a file of its own (tsan.rodata) in this directory at the start of
# each program, so the time says nothing in that build. What stays there is
# compared in all builds.
function(refused_temporary label directory)
  set(temporary "${directory}")
  file(GLOB entries "${directory}/*")
  old_directory("${directory}")
  refused("${label}" 2 temporary_in_project ${ARGN})
  file(GLOB left "${directory}/*")
  cp_assert_eq("${left}" "${entries}" "${label}: entries of ${directory}")
  is_old_directory(old "${directory}")
  if(NOT old AND NOT "${SANITIZER_FLAGS}" MATCHES "-fsanitize=[a-z,]*thread")
    cp_fail("${label}: an entry was made in ${directory}")
  endif()
endfunction()

# An incomplete check never passes.
function(refused label status reason)
  if(ARGN)
    copperline("${label}" "${status}" ${ARGN})
  else()
    copperline("${label}" "${status}" check schematic "${base}/project"
      --expect "${base}/expect.json")
  endif()
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_json_type(kind error "${out}" verdict)
  if(kind STREQUAL "STRING")
    cp_json_assert_eq("${out}" "incomplete" "${label}: verdict" verdict)
    cp_json_assert_off("${out}" "${label}: complete" complete)
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(has_difference label list kind)
  string(JSON count LENGTH "${out}" "${list}" items)
  set(kinds "")
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(i RANGE ${last})
      string(JSON item GET "${out}" "${list}" items ${i} kind)
      list(APPEND kinds "${item}")
    endforeach()
  endif()
  if(NOT "${kind}" IN_LIST kinds)
    cp_fail("${label}: no ${kind} in: ${kinds}")
  endif()
endfunction()

cp_install_stub("${base}/stub" "10.0.9" "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
