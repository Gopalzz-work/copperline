cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(base "${WORK}/subprocess-capture")
cp_make_empty("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")
cp_prepare_project("${base}/project")
cp_snapshot("${base}/project" project_before)

# A diagnostic on stderr must not enter the stdout capture or budget.
cp_install_stub("${base}/warn-stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/warn-stub/bin/stub-warn" "warn\n")
cp_run_stub("${base}/warn-stub" "${base}/empty" "${base}/cwd" out1 err1 res1
  inspect "${base}/project" --part R1)
cp_assert_eq("${res1}" "0" "stderr warning inspect exit (${err1})")
if(NOT "${err1}" STREQUAL "")
  message(FATAL_ERROR "stderr warning leaked to CLI stderr: ${err1}")
endif()
cp_json_assert_on("${out1}" "stderr warning ok" "ok")
cp_json_assert_eq("${out1}" "10.0.8" "stderr warning version"
  "toolchain" "selected" "version")
cp_json_assert_eq("${out1}" "e432beac2668303194ba2040274f9e5efe773fc0"
  "stderr warning commit" "toolchain" "selected" "commit")
cp_json_assert_eq("${out1}" "R1" "stderr warning selection"
  "selection" "reference")

# Malformed probe stdout is an external tool failure.
cp_install_stub("${base}/garbage-stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/garbage-stub/bin/stub-garbage" "garbage\n")
cp_run_stub("${base}/garbage-stub" "${base}/empty" "${base}/cwd" out2 err2 res2
  inspect "${base}/project" --part R1)
cp_expect_error("${res2}" "${out2}" "5" "external_tool_failure" "probe_failed"
  "malformed probe stdout")
cp_json_find_cli(garbage_idx "${out2}" "/garbage-stub/bin/kicad-cli")
if(garbage_idx LESS 0)
  message(FATAL_ERROR "Expected garbage stub candidate in available list")
endif()
cp_json_assert_on("${out2}" "garbage probe failed"
  "toolchain" "available" ${garbage_idx} "probe_failed")
cp_json_assert_eq("${out2}" "probe_failed" "garbage compatibility"
  "toolchain" "available" ${garbage_idx} "compatibility")
cp_json_assert_type("${out2}" "NULL" "garbage selected null"
  "toolchain" "selected")

# Oversized probe stdout exceeds the 256-byte capture budget.
cp_install_stub("${base}/oversize-stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/oversize-stub/bin/stub-oversize" "oversize\n")
cp_run_stub("${base}/oversize-stub" "${base}/empty" "${base}/cwd" out3 err3 res3
  inspect "${base}/project" --part R1)
cp_expect_error("${res3}" "${out3}" "5" "external_tool_failure" "probe_failed"
  "oversized probe stdout")
cp_json_find_cli(over_idx "${out3}" "/oversize-stub/bin/kicad-cli")
if(over_idx LESS 0)
  message(FATAL_ERROR "Expected oversize stub candidate in available list")
endif()
cp_json_assert_on("${out3}" "oversize probe failed"
  "toolchain" "available" ${over_idx} "probe_failed")
cp_json_assert_off("${out3}" "oversize not timed out"
  "toolchain" "available" ${over_idx} "timed_out")

# Continuous output must be stopped by the capture budget before the timeout.
cp_install_stub("${base}/flood-stub" "10.0.8"
  "e432beac2668303194ba2040274f9e5efe773fc0")
file(WRITE "${base}/flood-stub/bin/stub-flood" "flood\n")
cp_snapshot("${base}/flood-stub" flood_before)
file(REMOVE "${base}/flood-count.txt")
string(TIMESTAMP flood_start "%s")
cp_run("${base}/cwd" out4 err4 res4
  "${CMAKE_COMMAND}" -E env
  "PATH=${base}/empty"
  "ProgramFiles=${base}/empty"
  "KICAD_CLI=${base}/flood-stub/bin/kicad-cli${EXE_SUFFIX}"
  "KICAD_SHARE=${base}/flood-stub/share/kicad"
  "COPPERLINE_KICAD_TIMEOUT_MS=20000"
  "COPPERLINE_TEST_FLOOD_LOG=${base}/flood-count.txt"
  "${CLI}" inspect "${base}/project" --part R1)
string(TIMESTAMP flood_stop "%s")
math(EXPR flood_elapsed "${flood_stop}-${flood_start}")
cp_expect_error("${res4}" "${out4}" "5" "external_tool_failure" "probe_failed"
  "continuous output budget")
# This limit is wide, because the clock also measures the load of the computer. The
# number of texts below does not: the child waits 5 ms after each one, so more than
# 127 show an engine that stops the child too late.
if(NOT flood_elapsed LESS 20)
  message(FATAL_ERROR "Continuous output was not stopped while the child ran: ${flood_elapsed}s of the 20s timeout")
endif()
if(NOT EXISTS "${base}/flood-count.txt")
  message(FATAL_ERROR "Flood stub did not record its output progress")
endif()
file(STRINGS "${base}/flood-count.txt" flood_lines)
list(LENGTH flood_lines flood_chunks)
if(flood_chunks LESS 1 OR flood_chunks GREATER 127)
  message(FATAL_ERROR "Flood stub was not stopped near the capture budget: ${flood_chunks} chunks")
endif()
cp_json_find_cli(flood_idx "${out4}" "/flood-stub/bin/kicad-cli")
if(flood_idx LESS 0)
  message(FATAL_ERROR "Expected flood stub candidate in available list")
endif()
cp_json_assert_on("${out4}" "flood probe failed"
  "toolchain" "available" ${flood_idx} "probe_failed")
cp_json_assert_off("${out4}" "flood not classified as timeout"
  "toolchain" "available" ${flood_idx} "timed_out")
cp_snapshot("${base}/flood-stub" flood_after)
cp_assert_unchanged("${flood_before}" "${flood_after}"
  "flood stub preservation")

# A worker left behind by a successful child must not survive after exit.
if(UNIX AND NOT WIN32)
  cp_install_stub("${base}/leave-stub" "10.0.8"
    "e432beac2668303194ba2040274f9e5efe773fc0")
  file(WRITE "${base}/leave-stub/bin/stub-leave-worker" "leave\n")
  set(leave_pid_file "${base}/leave-worker.pid")
  file(REMOVE "${leave_pid_file}")
  cp_run("${base}/cwd" out5 err5 res5
    "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty"
    "ProgramFiles=${base}/empty"
    "KICAD_CLI=${base}/leave-stub/bin/kicad-cli${EXE_SUFFIX}"
    "KICAD_SHARE=${base}/leave-stub/share/kicad"
    "COPPERLINE_KICAD_TIMEOUT_MS=20000"
    "COPPERLINE_TEST_WORKER_PID=${leave_pid_file}"
    "${CLI}" inspect "${base}/project" --part R1)
  cp_assert_eq("${res5}" "0" "leave worker inspect exit (${err5})")
  cp_json_assert_eq("${out5}" "10.0.8" "leave worker selected version"
    "toolchain" "selected" "version")
  cp_json_assert_eq("${out5}" "R1" "leave worker selection"
    "selection" "reference")
  if(NOT EXISTS "${leave_pid_file}")
    message(FATAL_ERROR "Leave-worker mode did not record a child pid")
  endif()
  file(STRINGS "${leave_pid_file}" leave_pids)
  list(LENGTH leave_pids leave_pid_count)
  if(NOT leave_pid_count EQUAL 2)
    message(FATAL_ERROR "Leave-worker mode must record one worker pid per probe, got ${leave_pid_count}")
  endif()
  list(GET leave_pids 0 leave_pid_plain)
  list(GET leave_pids 1 leave_pid_commit)
  if(leave_pid_plain STREQUAL leave_pid_commit)
    message(FATAL_ERROR "Consecutive probes reused worker pid ${leave_pid_plain}")
  endif()
  foreach(leave_pid IN LISTS leave_pids)
    set(leave_alive TRUE)
    set(leave_attempt 0)
    while(leave_attempt LESS 40 AND leave_alive)
      execute_process(COMMAND /bin/sh -c "kill -0 ${leave_pid} 2>/dev/null"
        RESULT_VARIABLE leave_kill)
      if(leave_kill EQUAL 0)
        if(EXISTS "/proc/${leave_pid}/stat")
          file(READ "/proc/${leave_pid}/stat" leave_stat)
          string(REGEX MATCH "\\) Z " leave_zombie "${leave_stat}")
          if(NOT leave_zombie STREQUAL "")
            set(leave_kill 1)
          endif()
        endif()
      endif()
      if(leave_kill EQUAL 0)
        execute_process(COMMAND /bin/sh -c "sleep 0.05")
      else()
        set(leave_alive FALSE)
      endif()
      math(EXPR leave_attempt "${leave_attempt}+1")
    endwhile()
    if(leave_alive)
      execute_process(COMMAND /bin/sh -c "kill -9 ${leave_pid} 2>/dev/null")
      message(FATAL_ERROR "Leave-worker descendant ${leave_pid} survived CLI exit")
    endif()
  endforeach()
endif()

cp_snapshot("${base}/project" project_after)
cp_assert_unchanged("${project_before}" "${project_after}"
  "subprocess capture project preservation")
message(STATUS "PASS installed_subprocess_capture")
