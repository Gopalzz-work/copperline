# Shared steps of the cases for copperline simulate system. The case sets base,
# omc and timeout.
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/tmp" "${base}/out" "${base}/again")
set(fixture "${FIXTURES}/system-simulation")
set(mode "")
set(program "${CLI}")
set(more_environment "")

# New copies of the inputs.
function(fresh)
  file(REMOVE_RECURSE "${base}/in")
  file(MAKE_DIRECTORY "${base}/in")
  file(GLOB inputs "${fixture}/*.json" "${fixture}/*.mo")
  file(COPY ${inputs} DESTINATION "${base}/in")
endfunction()

# The text must be in the file, so that a change of the fixture is found.
function(edit name from to)
  file(READ "${base}/in/${name}" text)
  string(FIND "${text}" "${from}" place)
  if(place EQUAL -1)
    cp_fail("${name}: the text is missing: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" text "${text}")
  file(WRITE "${base}/in/${name}" "${text}")
endfunction()

# Values of the user that break each program that gets them. make reads
# MAKEFILES and stops at the error, and it only prints with -n.
file(MAKE_DIRECTORY "${base}/home" "${base}/library")
file(WRITE "${base}/library/package.mo" "This is not Modelica.\n")
file(WRITE "${base}/hostile.mk" "$(error copperline-secret)\n")
set(hostile "HOME=${base}/home" "OPENMODELICALIBRARY=${base}/library"
  "MAKEFLAGS=-n" "GNUMAKEFLAGS=-n" "MAKEFILES=${base}/hostile.mk"
  "OMC_CFLAGS_OPTIMIZATION=--copperline-secret"
  "OMC_LDFLAGS_LINK_TYPE=copperline-secret")

# The hash of a file, computed one time for the same bytes.
function(known_hash out_var path)
  file(SHA256 "${path}" key)
  get_property(hash GLOBAL PROPERTY "copperline_hash_${key}")
  if(NOT hash)
    hash_file(hash "${path}")
    set_property(GLOBAL PROPERTY "copperline_hash_${key}" "${hash}")
  endif()
  set(${out_var} "${hash}" PARENT_SCOPE)
endfunction()

# The path of the simulator in the report is the canonical path of omc.
function(check_solver label)
  file(REAL_PATH "${omc}" expected)
  string(JSON actual GET "${out}" solver path)
  string(REPLACE "\\" "/" actual "${actual}")
  if(WIN32)
    string(TOLOWER "${actual}" actual)
    string(TOLOWER "${expected}" expected)
  endif()
  cp_assert_eq("${actual}" "${expected}" "${label}: path of the simulator")
endfunction()

# Run in the directory out, so that a relative output has the same name in two
# directories. No private directory stays, and no input changes.
function(simulate label status)
  cp_snapshot("${base}/in" before)
  cp_run("${base}/out" out err result "${CMAKE_COMMAND}" -E env
    "TMPDIR=${base}/tmp" "TMP=${base}/tmp" "TEMP=${base}/tmp"
    "LANG=de_DE.UTF-8" "LC_ALL=de_DE.UTF-8" "LANGUAGE=de" ${hostile}
    "COPPERLINE_OMC=${omc}" "COPPERLINE_OMC_RECORDED=${fixture}/recorded"
    "COPPERLINE_OMC_STUB=${mode}" "COPPERLINE_SIM_TIMEOUT_MS=${timeout}"
    ${more_environment} "${program}" simulate system ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  cp_snapshot("${base}/in" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  file(GLOB left "${base}/tmp/copperline*" "${base}/out/copperline-simulation-*")
  cp_assert_eq("${left}" "" "${label}: private directories")
  file(GLOB left "${base}/home/*" "${base}/home/.*")
  list(FILTER left EXCLUDE REGEX "/[.][.]?$")
  cp_assert_eq("${left}" "" "${label}: files in the home directory")
  foreach(private IN ITEMS "${base}/tmp" "copperline-secret")
    string(FIND "${out}" "${private}" place)
    cp_assert_eq("${place}" "-1" "${label}: private text in the report")
  endforeach()
  cp_json_assert_eq("${out}" "copperline.simulation.v1" "${label}" schema)
  cp_json_assert_eq("${out}" "simulate_system" "${label}" operation)
  if(NOT status EQUAL 0)
    cp_json_get(verdict error "${out}" verdict)
    cp_json_get(complete error "${out}" complete)
    if(verdict STREQUAL "pass")
      cp_fail("${label}: a pass with the exit status ${status}")
    endif()
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# A refusal has no evidence directory.
function(refused label status reason)
  simulate("${label}" "${status}" ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_json_assert_off("${out}" "${label}: complete" complete)
  cp_json_assert_type("${out}" "NULL" "${label}: output" output)
  file(GLOB left "${base}/out/*")
  cp_assert_eq("${left}" "" "${label}: output")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The FNV-1a hash of the bytes of a small file, without the engine. The prime is
# 2^40 + 435. The hash has two halves of 32 bits, because CMake 4 writes a
# warning for each product that does not fit in 64 bits.
function(hash_file out_var path)
  file(READ "${path}" bytes HEX)
  string(REGEX MATCHALL "[0-9a-f][0-9a-f]" bytes "${bytes}")
  set(high 0xcbf29ce4)
  set(low 0x84222325)
  foreach(byte IN LISTS bytes)
    math(EXPR low "${low} ^ 0x${byte}")
    math(EXPR high "(${high} * 435 + ((${low} * 435) >> 32) + ((${low} & 0xffffff) << 8)) & 0xffffffff")
    math(EXPR low "(${low} * 435) & 0xffffffff")
  endforeach()
  # The first digit is a guard that keeps the zeros at the start.
  math(EXPR high "${high} + 0x100000000" OUTPUT_FORMAT HEXADECIMAL)
  math(EXPR low "${low} + 0x100000000" OUTPUT_FORMAT HEXADECIMAL)
  string(SUBSTRING "${high}" 3 8 high)
  string(SUBSTRING "${low}" 3 8 low)
  set(${out_var} "fnv1a64:${high}${low}" PARENT_SCOPE)
endfunction()

# Each entry of tests of the scenario is in the report by its id.
function(check_tests label name)
  file(READ "${base}/in/${name}" scenario)
  string(JSON entries LENGTH "${scenario}" tests)
  string(JSON tests LENGTH "${out}" tests)
  set(ids "")
  math(EXPR last_test "${tests} - 1")
  foreach(t RANGE ${last_test})
    string(JSON id GET "${out}" tests ${t} id)
    list(APPEND ids "${id}")
  endforeach()
  foreach(entry RANGE 1 ${entries})
    if(NOT "test-${entry}" IN_LIST ids)
      cp_fail("${label}: test-${entry} is not in the report: ${ids}")
    endif()
  endforeach()
endfunction()

function(find_run out_test out_run number)
  string(JSON tests LENGTH "${out}" tests)
  math(EXPR last_test "${tests} - 1")
  foreach(t RANGE ${last_test})
    string(JSON runs LENGTH "${out}" tests ${t} runs)
    math(EXPR last_run "${runs} - 1")
    foreach(r RANGE ${last_run})
      string(JSON value GET "${out}" tests ${t} runs ${r} run)
      if(value EQUAL number)
        set(${out_test} "${t}" PARENT_SCOPE)
        set(${out_run} "${r}" PARENT_SCOPE)
        return()
      endif()
    endforeach()
  endforeach()
  cp_fail("The report has no run ${number}.")
endfunction()

# Write the digest of a changed file to the scenario. out is the refusal of the
# old review, which states the new digest.
function(approve scenario member name)
  string(JSON message GET "${out}" error message)
  if(NOT message MATCHES "${name}.*(fnv1a64:[0-9a-f]+)")
    cp_fail("${name}: no digest in: ${message}")
  endif()
  set(digest "${CMAKE_MATCH_1}")
  file(READ "${base}/in/${scenario}" text)
  string(JSON old GET "${text}" reviewed "${member}")
  edit("${scenario}" "${old}" "${digest}")
endfunction()

# The state and the reason of one run.
function(check_run label number state reason)
  find_run(t r "${number}")
  cp_json_assert_eq("${out}" "${state}" "${label}: run ${number}"
    tests ${t} runs ${r} state)
  if(reason STREQUAL "")
    cp_json_assert_type("${out}" "NULL" "${label}: run ${number}"
      tests ${t} runs ${r} reason)
  else()
    cp_json_assert_eq("${out}" "${reason}" "${label}: run ${number}"
      tests ${t} runs ${r} reason)
  endif()
endfunction()

# The measured value as it is in the text. CMake changes a decimal number.
function(check_measured label number expected)
  string(FIND "${out}" "\"run\":${number}," place)
  string(SUBSTRING "${out}" "${place}" -1 text)
  string(REGEX MATCH "\"measured\":{\"value\":([-0-9.]+),\"unit\":\"([A-Za-z]+)\"}"
    found "${text}")
  cp_assert_eq("${CMAKE_MATCH_1} ${CMAKE_MATCH_2}" "${expected}"
    "${label}: value of run ${number}")
endfunction()

function(count_state out_var state)
  string(REGEX MATCHALL
    "\"run\":[0-9]+,\"operating_point\":\"[a-z_]+\",\"state\":\"${state}\""
    found "${out}")
  list(LENGTH found count)
  set(${out_var} "${count}" PARENT_SCOPE)
endfunction()

# The directory has the report with the same bytes as the standard output and
# each file that the report names, and no other file.
function(check_evidence label directory)
  file(READ "${directory}/report.json" stored)
  cp_assert_eq("${stored}" "${out}" "${label}: stored report")
  string(REGEX MATCHALL "\"name\":\"run-[0-9]+[.]csv\",\"hash\":\"fnv1a64:[0-9a-f]+\""
    found "${out}")
  set(expected "report.json")
  foreach(item IN LISTS found)
    string(REGEX REPLACE "^\"name\":\"([^\"]+)\".*$" "\\1" name "${item}")
    string(REGEX REPLACE "^.*\"hash\":\"([^\"]+)\"$" "\\1" stated "${item}")
    if(NOT EXISTS "${directory}/${name}")
      cp_fail("${label}: ${name} is in the report and not in the directory")
    endif()
    known_hash(actual "${directory}/${name}")
    cp_assert_eq("${stated}" "${actual}" "${label}: hash of ${name}")
    list(APPEND expected "${name}")
  endforeach()
  file(GLOB files RELATIVE "${directory}" "${directory}/*")
  list(SORT expected)
  list(SORT files)
  cp_assert_eq("${files}" "${expected}" "${label}: files")
endfunction()
fresh()
