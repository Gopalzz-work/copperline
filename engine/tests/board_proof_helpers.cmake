# Shared steps of the cases for the command "check board" without KiCad. A stub gives
# a report that KiCad 10.0.9 wrote for the same board. A case changes one answer or
# one input at a time.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${SCRIPTS}/test_helpers.cmake")
set(base "${WORK}/board-proof")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/tmp")
set(STUB_EXE "${PROOF_STUB}")
include("${SCRIPTS}/mcp_helpers.cmake" NO_POLICY_SCOPE)
cp_install_stub("${base}/stub" "10.0.9" "dbb37d93a26b6d60541c95be4c5ef2bf992c1ab3")
set(stub "${base}/stub/bin")
set(temporary "${base}/tmp")

# A new project and the first answers of the stub.
function(fresh)
  file(REMOVE_RECURSE "${base}/project" "${stub}/answers")
  file(REMOVE "${stub}/mode.txt" "${stub}/change.txt" "${stub}/needed.txt"
    "${stub}/table.txt" "${stub}/args.txt")
  foreach(type IN ITEMS kicad_pcb kicad_pro kicad_sch)
    file(COPY "${FIXTURES}/board-proof/proof.${type}" DESTINATION "${base}/project")
  endforeach()
  file(COPY "${FIXTURES}/board-proof/answers" DESTINATION "${stub}")
endfunction()

function(edit file from to)
  file(READ "${file}" text)
  string(FIND "${text}" "${from}" at)
  if(at EQUAL -1)
    cp_fail("${file} has no text: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  file(WRITE "${file}" "${text}")
endfunction()

# Run the command. It never changes the project, and it removes its private
# directory.
set(directory "${base}/cwd")
macro(start)
  cp_run("${directory}" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty" "TMPDIR=${temporary}"
    "TMP=${temporary}" "TEMP=${temporary}"
    "KICAD_CLI=${stub}/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/stub/share/kicad" ${ARGN})
endmacro()
function(copperline label status)
  cp_snapshot("${base}/project" before)
  start("${CLI}" check board ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  file(GLOB left "${base}/tmp/copperline*")
  cp_assert_eq("${left}" "" "${label}: temporary files")
  cp_snapshot("${base}/project" after)
  if(NOT EXISTS "${stub}/change.txt")
    cp_assert_eq("${after}" "${before}" "${label}: the project does not change")
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The complete record.
function(prove label status verdict)
  copperline("${label}" "${status}" "${base}/project/proof.kicad_pcb" --report full ${ARGN})
  cp_json_assert_eq("${out}" "copperline.board-proof.v1" "${label}: schema" schema)
  cp_json_assert_eq("${out}" "kicad" "${label}: label of the proof" proof)
  cp_json_assert_eq("${out}" "${verdict}" "${label}: verdict" verdict)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A proof that did not end has no result.
function(refused label status reason)
  if(ARGN)
    copperline("${label}" "${status}" ${ARGN})
  else()
    copperline("${label}" "${status}" "${base}/project/proof.kicad_pcb")
  endif()
  cp_json_assert_eq("${out}" "not_checked" "${label}: verdict" verdict)
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_eq("${out}" "${status}" "${label}: code" error code)
  cp_json_assert_eq("${out}" "copperline.board-proof-report.v1" "${label}: schema" schema)
  cp_json_assert_off("${out}" "${label}" ok)
  # Each member has a value (L6).
  foreach(member IN ITEMS category check object measured limit message recovery)
    cp_json_assert_type("${out}" STRING "${label}" error "${member}")
    string(JSON value GET "${out}" error "${member}")
    if(value STREQUAL "" OR value STREQUAL "none" OR value STREQUAL "internal")
      cp_fail("${label}: '${member}' has no value in ${out}")
    endif()
  endforeach()
  cp_json_type(kind error "${out}" checks)
  cp_assert_eq("${kind}" "checks-NOTFOUND" "${label}: no checks")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The object of the last error, as the end of a path.
function(object label name)
  string(JSON value GET "${out}" error object)
  if(NOT value MATCHES "(^|/)${name}$")
    cp_fail("${label}: the object is ${value}, not ${name}")
  endif()
endfunction()

# What the last error measured.
function(measured label text)
  cp_json_assert_eq("${out}" "${text}" "${label}: measured" error measured)
endfunction()

# The number of checks that the stub did, and their arguments.
function(checks_done label count)
  file(STRINGS "${stub}/args.txt" lines)
  list(LENGTH lines got)
  cp_assert_eq("${got}" "${count}" "${label}: number of KiCad checks")
  set(lines "${lines}" PARENT_SCOPE)
endfunction()
