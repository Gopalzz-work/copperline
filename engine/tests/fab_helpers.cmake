# Shared steps of the fabrication package tests.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(fab_fixture "${FIXTURES}/fab")
set(fab_board "${fab_fixture}/fab-mini.kicad_pcb")
set(fab_jlcpcb "${SOURCE_DIR}/profiles/fab-jlcpcb.json")

function(cp_fab_begin name)
  set(base "${WORK}/${name}")
  cp_make_empty("${base}")
  cp_make_empty("${base}/empty")
  cp_make_empty("${base}/cwd")
  set(base "${base}" PARENT_SCOPE)
endfunction()

# A fresh copy of the exported package, without its record.
function(cp_fab_package path)
  cp_make_empty("${path}")
  file(COPY "${fab_fixture}/mini/" DESTINATION "${path}")
  file(REMOVE "${path}/copperline-package.json")
endfunction()

# Replace one text in a file. The text must be there.
function(cp_fab_change path old new)
  file(READ "${path}" text)
  string(FIND "${text}" "${old}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "The file ${path} does not have the text ${old}")
  endif()
  string(REPLACE "${old}" "${new}" text "${text}")
  file(WRITE "${path}" "${text}")
endfunction()

# Add the text to the end of a Gerber file, before M02.
function(cp_fab_draw path text)
  cp_fab_change("${path}" "M02*" "${text}M02*")
endfunction()

# Write a record that agrees with the changed files and the board.
function(cp_fab_new_record path board)
  file(READ "${fab_fixture}/mini/copperline-package.json" record)
  file(SHA256 "${board}" hash)
  string(JSON record SET "${record}" "board" "sha256" "\"${hash}\"")
  string(JSON count LENGTH "${record}" "files")
  math(EXPR last "${count}-1")
  foreach(i RANGE ${last})
    string(JSON name GET "${record}" "files" ${i} "path")
    file(SHA256 "${path}/${name}" hash)
    string(JSON record SET "${record}" "files" ${i} "sha256" "\"${hash}\"")
  endforeach()
  file(WRITE "${path}/copperline-package.json" "${record}")
endfunction()

# Run a command and compare its exit code. The report goes to report.
function(cp_fab_run expected label)
  cp_run_no_cli("${base}/empty" "${base}/cwd" out err res ${ARGN})
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${res}" "${expected}" "${label}: exit code (${out})")
  set(report "${out}" PARENT_SCOPE)
endfunction()

function(cp_fab_check expected label path)
  cp_fab_run("${expected}" "${label}" check package "${path}" --profile "${fab_jlcpcb}" ${ARGN})
  set(report "${report}" PARENT_SCOPE)
endfunction()

# The state of one check.
function(cp_fab_state json check out_var)
  string(JSON count LENGTH "${json}" "checks")
  math(EXPR last "${count}-1")
  foreach(i RANGE ${last})
    string(JSON name GET "${json}" "checks" ${i} "check")
    if("${name}" STREQUAL "${check}")
      string(JSON state GET "${json}" "checks" ${i} "state")
      set(${out_var} "${state}" PARENT_SCOPE)
      return()
    endif()
  endforeach()
  message(FATAL_ERROR "The report has no check ${check}")
endfunction()

function(cp_fab_expect_state json check expected label)
  cp_fab_state("${json}" "${check}" state)
  cp_assert_eq("${state}" "${expected}" "${label}: ${check}")
endfunction()

# Look for a failure. Give the object and the other name, or an empty text for
# any of them.
function(cp_fab_expect_failure json check code object other label)
  string(JSON count LENGTH "${json}" "failures")
  if(count GREATER 0)
    math(EXPR last "${count}-1")
    foreach(i RANGE ${last})
      string(JSON got_check GET "${json}" "failures" ${i} "check")
      string(JSON got_code GET "${json}" "failures" ${i} "code")
      string(JSON got_object ERROR_VARIABLE ignored GET "${json}" "failures" ${i} "object")
      string(JSON got_other ERROR_VARIABLE ignored GET "${json}" "failures" ${i} "other")
      if("${got_check}" STREQUAL "${check}" AND "${got_code}" STREQUAL "${code}"
         AND ("${object}" STREQUAL "" OR "${got_object}" STREQUAL "${object}")
         AND ("${other}" STREQUAL "" OR "${got_other}" STREQUAL "${other}"))
        return()
      endif()
    endforeach()
  endif()
  message(FATAL_ERROR "${label}: no failure ${check} ${code} '${object}' '${other}' in ${json}")
endfunction()

# The reason of a check that is not checked.
function(cp_fab_expect_reason json check reason object label)
  string(JSON count LENGTH "${json}" "not_checked")
  if(count GREATER 0)
    math(EXPR last "${count}-1")
    foreach(i RANGE ${last})
      string(JSON got_check GET "${json}" "not_checked" ${i} "check")
      if("${got_check}" STREQUAL "${check}")
        string(JSON got_reason GET "${json}" "not_checked" ${i} "reason")
        string(JSON got_object ERROR_VARIABLE ignored GET "${json}" "not_checked" ${i} "object")
        cp_assert_eq("${got_reason}" "${reason}" "${label}: reason of ${check}")
        if(NOT "${object}" STREQUAL "")
          cp_assert_eq("${got_object}" "${object}" "${label}: object of ${check}")
        endif()
        return()
      endif()
    endforeach()
  endif()
  message(FATAL_ERROR "${label}: ${check} is not in the list of checks without a result: ${json}")
endfunction()

function(cp_fab_expect_text json expected label)
  string(FIND "${json}" "${expected}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "${label}: ${expected} is not in ${json}")
  endif()
endfunction()

function(cp_fab_expect_error expected_reason label)
  cp_fab_run(2 "${label}" ${ARGN})
  cp_json_assert_off("${report}" "${label}: ok" "ok")
  cp_json_assert_eq("${report}" "${expected_reason}" "${label}: reason" "error" "reason")
  set(report "${report}" PARENT_SCOPE)
endfunction()

# Check a package that needs very many steps. The time limit is much longer than
# the check needs, also with a slow build, and much shorter than the time without
# a limit of the steps.
function(cp_fab_timed label)
  execute_process(COMMAND "${CLI}" check package ${ARGN} --profile "${fab_jlcpcb}"
    WORKING_DIRECTORY "${base}/cwd" RESULT_VARIABLE res OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 45)
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${res}" "3" "${label}: exit code")
  set(report "${out}" PARENT_SCOPE)
endfunction()
