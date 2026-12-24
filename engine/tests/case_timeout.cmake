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

string(TIMESTAMP start "%s")
cp_run("${base}/cwd" out err res
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/hang/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/hang/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=200"
  "${CLI}" inspect "${base}/project" --part R1)
string(TIMESTAMP stop "%s")
math(EXPR elapsed "${stop}-${start}")

cp_expect_error("${res}" "${out}" "6" "timeout" "timeout" "timeout")
# The child sleeps for 30 seconds. A slow computer needs some seconds to start the
# programs, but it does not wait for the child.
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
file(REMOVE "${desc_pid_file}")
# The child must start its descendant before the limit. A slow computer can need
# more time for this, so the case repeats with a longer limit until it did.
foreach(desc_limit IN ITEMS 1 4 16)
  string(TIMESTAMP desc_start "%s")
  cp_run("${base}/cwd" out_desc err_desc res_desc
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/hang-desc/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/hang-desc/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS=${desc_limit}000"
    "COPPERLINE_TEST_WORKER_PID=${desc_pid_file}"
    "${CLI}" inspect "${base}/project" --part R1)
  string(TIMESTAMP desc_stop "%s")
  math(EXPR desc_elapsed "${desc_stop}-${desc_start}")
  cp_expect_error("${res_desc}" "${out_desc}" "6" "timeout" "timeout"
    "descendant timeout")
  # The child and its descendant sleep for 30 seconds.
  if(desc_elapsed GREATER 25)
    message(FATAL_ERROR "Descendant timeout took ${desc_elapsed} seconds")
  endif()
  if(EXISTS "${desc_pid_file}")
    break()
  endif()
endforeach()
if(NOT EXISTS "${desc_pid_file}")
  message(FATAL_ERROR "Descendant stub did not record a child pid")
endif()
file(STRINGS "${desc_pid_file}" desc_pid LIMIT_COUNT 1)
cp_await_pid_dead("${desc_pid}" "timeout descendant")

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
