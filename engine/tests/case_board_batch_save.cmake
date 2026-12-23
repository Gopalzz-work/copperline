# An apply of a board batch that stops at each step (#62). The old or the new
# board is complete at each stop, and the installed program recovers the old one.
include("${SCRIPTS}/test_helpers.cmake" NO_POLICY_SCOPE)
cmake_policy(SET CMP0054 NEW)

set(base "${WORK}/save")
set(project "${base}/amp")
set(state "${project}.copperline")
set(preview "${project}.copperline-preview")
set(STOPPED 99)
cp_make_empty("${base}")

function(start)
  file(REMOVE_RECURSE "${project}" "${state}")
  file(MAKE_DIRECTORY "${project}")
  file(WRITE "${project}/amp.kicad_pro"
    "{\"board\": {\"design_settings\": {\"rules\": {\"min_clearance\": 0.1}}}, \"meta\": {\"version\": 3}}\n")
  file(WRITE "${project}/amp.kicad_sch"
    "(kicad_sch (version 20260306) (generator \"x\") (uuid \"11111111-1111-4111-8111-111111111111\"))\n")
  file(COPY_FILE "${FIXTURES}/boards/kicad-10/current/all-objects.kicad_pcb"
    "${project}/amp.kicad_pcb")
endfunction()

function(run out_var result_var stop)
  cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env
    "COPPERLINE_TEST_TX_STOP=${stop}" ${ARGN})
  cp_assert_eq("${err}" "" "stderr of ${ARGN}")
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

start()
cp_snapshot("${project}" old)
# The edits can have the line endings of Windows.
cp_write_crlf("${base}/edits.txt"
  "move c0b0a1d0-0000-4000-8000-00000000007a 1 0\n\nlimit min_clearance 0.15\n")
file(READ "${base}/edits.txt" bytes HEX)
if(NOT bytes MATCHES "300d0a0d0a6c" OR bytes MATCHES "0d0d")
  cp_fail("the edits do not have the line endings of Windows: ${bytes}")
endif()
run(out result 0 "${BATCH_EXE}" save amp amp edits.txt stub)
cp_assert_eq("${result}" "0" "preview: ${out}")
cp_snapshot("${project}" same)
cp_assert_unchanged("${old}" "${same}" "the preview")
cp_snapshot("${preview}/project" new)
if(old STREQUAL new)
  cp_fail("the batch changes nothing")
endif()

run(out result 0 "${BATCH_EXE}" difference amp)
cp_assert_eq("${out}" "layout 0\napplied 0\n" "no difference before the apply")

# The directory for temporary files must be outside the project.
file(MAKE_DIRECTORY "${project}/tmp")
cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env "TMPDIR=${project}/tmp"
  "TMP=${project}/tmp" "TEMP=${project}/tmp" "${BATCH_EXE}" save amp amp edits.txt stub)
cp_assert_match("${out}" "^refused temporary_in_project:" "temporary files in the project")
file(REMOVE_RECURSE "${project}/tmp")

# A link instead of the board is not read.
if(NOT CMAKE_HOST_WIN32)
  file(RENAME "${project}/amp.kicad_pcb" "${base}/other.kicad_pcb")
  file(CREATE_LINK "${base}/other.kicad_pcb" "${project}/amp.kicad_pcb" SYMBOLIC)
  run(out result 0 "${BATCH_EXE}" difference amp)
  cp_assert_match("${out}" "^refused path_escape:" "a link to a board")
endif()

set(done FALSE)
set(recoveries 0)
set(stop 1)
while(NOT done AND stop LESS 60)
  start()
  run(out result ${stop} "${FAULT_CLI}" tx-test-apply amp amp.copperline-preview/project)
  if(result EQUAL 0)
    set(done TRUE)
    break()
  endif()
  cp_assert_eq("${result}" "${STOPPED}" "stop ${stop}: ${out}")
  if(EXISTS "${state}/pending")
    run(json result 0 "${CLI}" tx amp)
    string(JSON digest GET "${json}" transaction digest)
    run(json result 0 "${CLI}" tx amp --recover "${digest}")
    cp_assert_eq("${result}" "0" "recovery ${stop}: ${json}")
    math(EXPR recoveries "${recoveries} + 1")
  endif()
  cp_snapshot("${project}" now)
  cp_assert_unchanged("${old}" "${now}" "stop ${stop}")
  math(EXPR stop "${stop} + 1")
endwhile()
if(NOT done OR recoveries LESS 5)
  cp_fail("The test stopped only ${recoveries} open transactions.")
endif()
cp_snapshot("${project}" now)
cp_assert_unchanged("${new}" "${now}" "the complete change")
