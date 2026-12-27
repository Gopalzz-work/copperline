cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/timeout")
cp_make_empty("${base}")
cp_prepare_project("${base}/project")
cp_install_stub("${base}/hang" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/hang/bin/stub-hang" "hang\n")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_snapshot("${base}/project" project_before)
cp_snapshot("${base}/hang" stub_before)

function(cp_pid_alive pid out_var)
  if(WIN32)
    execute_process(COMMAND tasklist /FI "PID eq ${pid}" /NH
      RESULT_VARIABLE tl_res OUTPUT_VARIABLE tl_out ERROR_QUIET)
    string(FIND "${tl_out}" "${pid}" tl_pos)
    if(NOT tl_res EQUAL 0 OR tl_pos EQUAL -1)
      set(${out_var} FALSE PARENT_SCOPE)
    else()
      set(${out_var} TRUE PARENT_SCOPE)
    endif()
  else()
    execute_process(COMMAND /bin/sh -c "kill -0 ${pid} 2>/dev/null"
      RESULT_VARIABLE kill_res)
    set(alive FALSE)
    if(kill_res EQUAL 0)
      set(alive TRUE)
      if(EXISTS "/proc/${pid}/stat")
        file(READ "/proc/${pid}/stat" stat_text)
        string(REGEX MATCH "\\) Z " zombie "${stat_text}")
        if(NOT zombie STREQUAL "")
          set(alive FALSE)
        endif()
      endif()
    endif()
    set(${out_var} "${alive}" PARENT_SCOPE)
  endif()
endfunction()

function(cp_await_pid_dead pid label)
  set(attempt 0)
  set(alive TRUE)
  if(WIN32)
    set(max_attempts 5)
  else()
    set(max_attempts 40)
  endif()
  while(attempt LESS ${max_attempts} AND alive)
    cp_pid_alive("${pid}" alive)
    if(alive)
      if(WIN32)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1)
      else()
        execute_process(COMMAND /bin/sh -c "sleep 0.05")
      endif()
    endif()
    math(EXPR attempt "${attempt}+1")
  endwhile()
  if(alive)
    if(WIN32)
      execute_process(COMMAND taskkill /F /PID "${pid}"
        OUTPUT_QUIET ERROR_QUIET)
    else()
      execute_process(COMMAND /bin/sh -c "kill -9 ${pid} 2>/dev/null")
    endif()
    message(FATAL_ERROR "Descendant ${pid} survived ${label}")
  endif()
endfunction()

# The engine must stop the child soon after its limit. The clock of this case also
# measures the load of the computer, so its limit below is wide. The child counts
# its own steps of 10 ms. This number does not increase with the load. So it finds
# an engine that stops the child 4 seconds too late. The answer has the number of
# steps, and a fault that is empty if the child stopped in time.
function(cp_child_steps file limit_ms steps_var fault_var)
  set(steps 0)
  set(fault "")
  if(EXISTS "${file}")
    file(SIZE "${file}" size)
    # Each step is a letter and a line end.
    math(EXPR steps "${size} / 2")
  endif()
  file(REMOVE "${file}")
  math(EXPR most "(${limit_ms} + 4000) / 10")
  if(steps GREATER most)
    set(fault "the child made ${steps} steps of 10 ms with a limit of ${limit_ms} ms")
  endif()
  set(${steps_var} "${steps}" PARENT_SCOPE)
  set(${fault_var} "${fault}" PARENT_SCOPE)
endfunction()

# Without a step, the number shows nothing.
function(cp_child_fault steps fault out_var)
  if(fault STREQUAL "" AND steps EQUAL 0)
    set(fault "the child made no step")
  endif()
  set(${out_var} "${fault}" PARENT_SCOPE)
endfunction()

# Proofs: no file, an empty file, one step, and one step too many.
file(REMOVE "${base}/proof.txt")
foreach(proof IN ITEMS "none|no step" "0|no step" "1|" "420|" "421|421 steps")
  string(REGEX MATCH "^([^|]*)[|](.*)$" ignored "${proof}")
  set(count "${CMAKE_MATCH_1}")
  set(expected "${CMAKE_MATCH_2}")
  if(NOT count STREQUAL "none")
    string(REPEAT "x\n" "${count}" lines)
    file(CONFIGURE OUTPUT "${base}/proof.txt" CONTENT "${lines}" @ONLY NEWLINE_STYLE LF)
  endif()
  cp_child_steps("${base}/proof.txt" 200 steps fault)
  cp_child_fault("${steps}" "${fault}" fault)
  if((expected STREQUAL "" AND NOT fault STREQUAL "")
      OR (NOT expected STREQUAL "" AND NOT fault MATCHES "${expected}"))
    message(FATAL_ERROR "The proof ${count} of the child steps gives '${fault}'")
  endif()
endforeach()

string(TIMESTAMP start "%s")
cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/hang/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/hang/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "COPPERLINE_TEST_HANG_LOG=${base}/steps.txt"
  "${CLI}" inspect "${base}/project" --part R1)
string(TIMESTAMP stop "%s")
math(EXPR elapsed "${stop}-${start}")

cp_expect_error("${res}" "${out}" "6" "timeout" "timeout" "timeout")
# A slow computer can reach this short limit before the first step.
cp_child_steps("${base}/steps.txt" 200 steps fault)
cp_assert_eq("${fault}" "" "timeout")
# This wide limit shows only that the command does not wait for the end of the
# child, which is after 30 seconds.
if(elapsed GREATER 20)
  message(FATAL_ERROR "Timeout took ${elapsed} seconds; child was not bounded")
endif()
cp_json_assert_type("${out}" "NULL" "selected null" "toolchain" "selected")
cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}" "timeout project preservation")
cp_snapshot("${base}/hang" stub_after)
cp_assert_unchanged("${stub_before}" "${stub_after}" "timeout library preservation")

# A timeout must terminate descendants of the timed-out child.
cp_install_stub("${base}/hang-desc" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/hang-desc/bin/stub-hang-descendant" "hang-descendant\n")
set(desc_pid_file "${base}/hang-desc.pid")
# The child must start its descendant and make a step before the limit. A slow
# computer can need more time, so the case repeats with a longer limit until it did.
foreach(desc_limit IN ITEMS 1 4 16)
  file(REMOVE "${desc_pid_file}")
  string(TIMESTAMP desc_start "%s")
  cp_run("${base}/cwd" out_desc err_desc res_desc
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/hang-desc/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/hang-desc/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS=${desc_limit}000"
    "COPPERLINE_TEST_WORKER_PID=${desc_pid_file}"
    "COPPERLINE_TEST_HANG_LOG=${base}/steps.txt"
    "${CLI}" inspect "${base}/project" --part R1)
  string(TIMESTAMP desc_stop "%s")
  math(EXPR desc_elapsed "${desc_stop}-${desc_start}")
  cp_expect_error("${res_desc}" "${out_desc}" "6" "timeout" "timeout"
    "descendant timeout")
  cp_child_steps("${base}/steps.txt" ${desc_limit}000 steps fault)
  cp_assert_eq("${fault}" "" "descendant timeout")
  # The child and its descendant end after 30 seconds.
  if(desc_elapsed GREATER 25)
    message(FATAL_ERROR "Descendant timeout took ${desc_elapsed} seconds")
  endif()
  if(EXISTS "${desc_pid_file}")
    file(STRINGS "${desc_pid_file}" desc_pid LIMIT_COUNT 1)
    cp_await_pid_dead("${desc_pid}" "timeout descendant")
    if(steps GREATER 0)
      break()
    endif()
  endif()
endforeach()
if(NOT EXISTS "${desc_pid_file}")
  message(FATAL_ERROR "Descendant stub did not record a child pid")
endif()
cp_child_fault("${steps}" "" fault)
cp_assert_eq("${fault}" "" "descendant timeout")

cp_prepare_project("${base}/recorded")
file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
  "${base}/recorded/copperline-toolchain.json" ONLY_IF_DIFFERENT)
file(READ "${base}/recorded/copperline-toolchain.json" prof)
string(REPLACE "\"10.0.8\"" "\"10.0.10\"" prof "${prof}")
string(REPLACE "\"e432beac2668303194ba2040274f9e5efe773fc0\""
  "\"2222222222222222222222222222222222222222\"" prof "${prof}")
file(WRITE "${base}/recorded/copperline-toolchain.json" "${prof}")
cp_snapshot("${base}/recorded" recorded_before)
# A tested build after the slow one must not hide the timeout. A list in cmake
# cannot hold the separator of Windows, so that host has only the slow one.
set(search_path "${base}/hang/bin")
if(NOT WIN32)
  cp_install_stub("${base}/after" "10.0.8" "e432beac2668303194ba2040274f9e5efe773fc0")
  string(APPEND search_path ":${base}/after/bin")
endif()
cp_run("${base}/cwd" out2 err2 res2
  "${CMAKE_COMMAND}" -E env
  "PATH=${search_path}"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI="
  "KICAD_SHARE="
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "${CLI}" inspect "${base}/recorded" --part R1)
cp_expect_error("${res2}" "${out2}" "6" "timeout" "timeout" "recorded timeout")
cp_json_assert_type("${out2}" "NULL" "recorded timeout selected null"
  "toolchain" "selected")
cp_snapshot("${base}/recorded" recorded_after)
cp_assert_unchanged("${recorded_before}" "${recorded_after}" "recorded timeout preservation")
message(STATUS "PASS installed_timeout")
