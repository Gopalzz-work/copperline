# Shared steps of the installed reference circuit cases. Each case uses a
# private copy of the example. The reviewer in a copy is synthetic.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/part_helpers.cmake" NO_POLICY_SCOPE)

set(ref_example "${SOURCE_DIR}/reference-circuits/adjustable-linear-regulator")

# Replace the first FROM that follows ANCHOR in one file.
function(cp_ref_edit file anchor from to)
  file(READ "${file}" text)
  string(REPLACE "\r" "" text "${text}")
  string(FIND "${text}" "${anchor}" start)
  if(start EQUAL -1)
    message(FATAL_ERROR "${file} has no text: ${anchor}")
  endif()
  string(SUBSTRING "${text}" 0 ${start} head)
  string(SUBSTRING "${text}" ${start} -1 tail)
  string(FIND "${tail}" "${from}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${file} has no text after ${anchor}: ${from}")
  endif()
  string(LENGTH "${from}" length)
  math(EXPR rest "${at}+${length}")
  string(SUBSTRING "${tail}" 0 ${at} middle)
  string(SUBSTRING "${tail}" ${rest} -1 tail)
  file(WRITE "${file}" "${head}${middle}${to}${tail}")
endfunction()

# Require a text of the report. CMake does not keep decimal numbers exactly.
function(cp_ref_text json label text)
  string(FIND "${json}" "${text}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${label}: no ${text} in ${json}")
  endif()
endfunction()

# Run one check in DIRECTORY. The input files must stay unchanged.
function(cp_ref_check directory label status)
  cp_snapshot("${directory}" before)
  cp_run_no_cli("${base}/empty" "${directory}" out err result
    check reference ${ARGN})
  cp_snapshot("${directory}" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: input files")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_assert_eq("${result}" "${status}" "${label}: exit status (${out})")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Put a synthetic review of the present content into a circuit file.
function(cp_ref_review directory file)
  cp_ref_check("${directory}" "before the review of ${file}" 3 "${file}")
  string(JSON digest GET "${out}" circuits 0 digest)
  cp_ref_edit("${directory}/${file}" "{" "{" "{\"review\": {\"reviewer\": \"R. Example\", \"date\": \"2026-12-23\", \"statement\": \"Synthetic review for a test\", \"digest\": \"${digest}\"},")
  cp_ref_check("${directory}" "after the review of ${file}" 0 "${file}")
endfunction()

# A private copy of the example with a reviewed circuit.
function(cp_ref_prepare directory)
  file(REMOVE_RECURSE "${directory}")
  file(COPY "${ref_example}/" DESTINATION "${directory}")
  cp_ref_review("${directory}" circuit.json)
endfunction()

# Require a report with exactly the given blockers: INSTANCE CODE ITEM...
# The instance of a circuit file is "none".
function(cp_ref_blockers directory label file)
  cp_ref_check("${directory}" "${label}" 3 "${file}")
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_json_assert_type("${out}" "NULL" "${label}: binding" binding)
  set(expected ${ARGN})
  list(LENGTH expected length)
  math(EXPR count "${length}/3")
  string(JSON shown GET "${out}" blockers)
  cp_json_assert_eq("${out}" "${count}" "${label}: count of ${shown}"
    blocker_count)
  set(at 0)
  while(at LESS length)
    list(SUBLIST expected ${at} 3 row)
    list(GET row 0 instance)
    list(GET row 1 code)
    list(GET row 2 item)
    if(instance STREQUAL "none")
      cp_part_find("${out}" "${label}" blockers -- code "${code}"
        item "${item}")
      cp_json_assert_type("${out}" "NULL" "${label}: instance" blockers
        ${found_index} instance)
    else()
      cp_part_find("${out}" "${label}" blockers -- instance "${instance}"
        code "${code}" item "${item}")
    endif()
    math(EXPR at "${at}+3")
  endwhile()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Require an error of the input: exit status 2 and the reason.
function(cp_ref_error directory label reason)
  cp_ref_check("${directory}" "${label}" 2 ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}: ${out}" error reason)
  cp_json_assert_off("${out}" "${label}: ok" ok)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# Give the open reviews as a list of INSTANCE|ITEM|CHANGE.
function(cp_ref_open json out_var)
  string(JSON count LENGTH "${json}" review needs_review)
  set(rows "")
  set(at 0)
  while(at LESS count)
    string(JSON instance GET "${json}" review needs_review ${at} instance)
    string(JSON item GET "${json}" review needs_review ${at} item)
    string(JSON change GET "${json}" review needs_review ${at} change)
    list(APPEND rows "${instance}|${item}|${change}")
    math(EXPR at "${at}+1")
  endwhile()
  set(${out_var} "${rows}" PARENT_SCOPE)
endfunction()
