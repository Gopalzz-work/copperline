# Shared steps of the two cases of ticket #20. The case sets base, program_env
# with the settings of the programs, and a copy of the project in base/project.
cmake_policy(SET CMP0054 NEW)
set(simulation "${FIXTURES}/simulation")

# The bench of the fixture. FILE FROM TO triples edit its files.
function(fresh_bench)
  file(REMOVE_RECURSE "${base}/bench")
  file(MAKE_DIRECTORY "${base}/bench")
  file(COPY "${simulation}/bench.json" "${simulation}/follower.lib"
    "${simulation}/requirements.json" "${simulation}/requirements-violation.json"
    DESTINATION "${base}/bench")
  set(edits ${ARGN})
  while(edits)
    list(POP_FRONT edits name from to)
    cp_schem_edit("${base}/bench/${name}" "${from}" "${to}")
  endwhile()
endfunction()

# Run the command. Nothing changes the project, and no private file stays. The
# output directory exists only after a report without an error, and it has the
# same report. ARGN replaces the name of the requirements.
function(simulate label status verdict)
  set(requirements "requirements.json")
  if(ARGN)
    set(requirements "${ARGN}")
  endif()
  file(REMOVE_RECURSE "${base}/output")
  file(MAKE_DIRECTORY "${base}/output")
  cp_snapshot("${base}/project" before)
  cp_snapshot("${base}/bench" bench_before)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    ${program_env} "TMPDIR=${base}/tmp" "TMP=${base}/tmp" "TEMP=${base}/tmp"
    "SPICE_LIB_DIR=${base}/spice" "SPICE_SCRIPTS=${base}/spice"
    "${CLI}" simulate circuit "${base}/project" --bench "${base}/bench/bench.json"
    --requirements "${base}/bench/${requirements}" --output "${base}/output/new")
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_snapshot("${base}/project" after)
  cp_assert_unchanged("${before}" "${after}" "${label}: project")
  cp_snapshot("${base}/bench" bench_after)
  cp_assert_unchanged("${bench_before}" "${bench_after}" "${label}: bench")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" verdict)
  cp_json_assert_eq("${out}" "not_verified" "${label}: review" review)
  cp_json_type(kind error "${out}" error)
  file(GLOB made RELATIVE "${base}/output" "${base}/output/*")
  if(kind STREQUAL "NULL")
    cp_assert_eq("${made}" "new" "${label}: output")
    file(READ "${base}/output/new/report.json" stored)
    if(NOT stored STREQUAL out)
      cp_fail("${label}: the stored report is not the report of the command")
    endif()
  else()
    cp_assert_eq("${made}" "" "${label}: output after an error")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# An error before the first run.
function(refuse label status reason)
  simulate("${label}" "${status}" incomplete)
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_off("${out}" "${label}: complete" complete)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# State the hash of an edited model in the bench. The report of the refused
# file has it.
function(accept_model label)
  file(READ "${simulation}/bench.json" text)
  string(REGEX MATCH "fnv1a64:[0-9a-f]+" stated "${text}")
  refuse("${label}: not reviewed" 2 model_changed)
  string(JSON found GET "${out}" inputs 2 hash)
  cp_schem_edit("${base}/bench/bench.json" "${stated}" "${found}")
endfunction()

# The report has a note with this code that names the subject. Without a
# subject, it has no such note.
function(note_is label code subject)
  string(JSON count LENGTH "${out}" not_checked)
  set(found "")
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(index RANGE ${last})
      string(JSON item GET "${out}" not_checked ${index})
      if(item MATCHES "\"${code}\"")
        set(found "${item}")
      endif()
    endforeach()
  endif()
  if(subject STREQUAL "")
    cp_assert_eq("${found}" "" "${label}: ${code}")
  else()
    cp_assert_match("${found}" "${subject}" "${label}: ${code}")
  endif()
endfunction()

# The state and the reason of a run of the fixture: 1 to 17 are of the test
# dc, 18 is of start, and 19 is of corner.
function(run_is label number state reason)
  set(test 0)
  math(EXPR index "${number} - 1")
  if(number GREATER 17)
    math(EXPR test "${number} - 17")
    set(index 0)
  endif()
  cp_json_assert_eq("${out}" "${number}" "${label}" tests ${test} runs ${index} run)
  cp_json_assert_eq("${out}" "${state}" "${label}: run ${number}: state"
    tests ${test} runs ${index} state)
  cp_json_assert_eq("${out}" "${reason}" "${label}: run ${number}: reason"
    tests ${test} runs ${index} reason)
endfunction()

# The value of a run of the fixture in millionths of its unit, inside a range.
function(value_is label number low high)
  set(test 0)
  math(EXPR index "${number} - 1")
  if(number GREATER 17)
    math(EXPR test "${number} - 17")
    set(index 0)
  endif()
  string(JSON value GET "${out}" tests ${test} runs ${index} measured value)
  if(value LESS low OR value GREATER high)
    cp_fail("${label}: run ${number}: ${value} is not from ${low} to ${high}")
  endif()
endfunction()

# The values that fixtures/simulation/README.md calculates.
function(values_are_right label)
  value_is("${label}" 1 2.49990 2.50010)
  value_is("${label}" 6 2.42540 2.42560)
  value_is("${label}" 11 2.57540 2.57560)
  value_is("${label}" 18 1.1513 1.1523)
  value_is("${label}" 19 317.9 318.7)
endfunction()
