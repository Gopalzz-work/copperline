# An interrupted change of several files, its recovery, and the undo of a
# finished change. The fault program makes the change, because each production
# command that makes one needs KiCad. The installed program recovers it.
include("${CMAKE_CURRENT_LIST_DIR}/test_helpers.cmake" NO_POLICY_SCOPE)
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)

set(base "${WORK}/tx")
set(project "${base}/my project")
set(content "${base}/content")
set(state "${project}.copperline")
set(STOPPED 99)

# One replaced, one deleted and one new file.
function(tx_start)
  cp_make_empty("${base}")
  file(MAKE_DIRECTORY "${project}" "${content}/power")
  foreach(directory IN ITEMS "${project}" "${content}")
    file(WRITE "${directory}/mini.kicad_pro" "{}\n")
    file(WRITE "${directory}/notes.txt" "notes\n")
  endforeach()
  file(WRITE "${project}/mini.kicad_sch" "old root\n")
  file(WRITE "${project}/gone.kicad_sch" "old sheet\n")
  file(WRITE "${content}/mini.kicad_sch" "new root\n")
  file(WRITE "${content}/power/new.kicad_sch" "new sheet\n")
endfunction()

function(tx_run out_var result_var program stop)
  cp_run("${base}" out err result "${CMAKE_COMMAND}" -E env
    "COPPERLINE_TEST_TX_STOP=${stop}" "${program}" ${ARGN})
  cp_assert_eq("${err}" "" "stderr of ${ARGN}")
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

function(tx_apply result_var stop)
  tx_run(out result "${FAULT_CLI}" "${stop}" tx-test-apply "my project" content)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

# Show the transaction and check the promises of each report.
function(tx_show json_var)
  tx_run(json result "${CLI}" 0 tx "my project" ${ARGN})
  cp_assert_eq("${result}" "0" "status: ${json}")
  cp_json_assert_on("${json}" "status" "ok")
  cp_json_assert_eq("${json}" "copperline.tx.v1" "schema" "schema")
  cp_json_assert_off("${json}" "approval" "approvals_restored")
  cp_json_assert_type("${json}" "NULL" "error" "error")
  set(${json_var} "${json}" PARENT_SCOPE)
endfunction()

# Recover with the digest of the report, and stop at a step.
function(tx_recover json_var result_var program stop)
  tx_show(json ${ARGN})
  string(JSON digest GET "${json}" "transaction" "digest")
  string(JSON next GET "${json}" "next")
  set(command "copperline tx \"my project\"")
  if(ARGN)
    string(APPEND command " --checkpoint ${ARGV5}")
  endif()
  cp_assert_eq("${next}" "${command} --recover ${digest}" "next command")
  tx_run(json result "${program}" "${stop}" tx "my project" ${ARGN}
    --recover "${digest}")
  set(${json_var} "${json}" PARENT_SCOPE)
  set(${result_var} "${result}" PARENT_SCOPE)
endfunction()

tx_start()
cp_snapshot("${project}" old_files)
cp_snapshot("${content}" new_files)

# A project without a transaction.
tx_show(json)
cp_json_assert_type("${json}" "NULL" "no transaction" "transaction")
cp_json_assert_type("${json}" "NULL" "no next" "next")
cp_assert_absent("${state}" "status")
tx_run(json result "${CLI}" 0 tx-test-apply "my project" content)
cp_assert_eq("${result}" "2" "the test command is not in the product")

# Stop the change at each step, and stop its recovery at each step.
set(stop 1)
set(change_done FALSE)
set(recoveries 0)
while(NOT change_done AND stop LESS 60)
  set(again 1)
  set(done FALSE)
  while(NOT done AND again LESS 60)
    tx_start()
    tx_apply(result ${stop})
    if(result EQUAL 0)
      set(change_done TRUE)
      set(done TRUE)
      break()
    endif()
    cp_assert_eq("${result}" "${STOPPED}" "stop ${stop}")
    if(NOT EXISTS "${state}/pending")
      set(done TRUE)
    else()
      # Another change waits for the recovery.
      if(again EQUAL 1)
        tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
        cp_expect_error("${result}" "${json}" 3 "open_transaction"
          "transaction_pending" "stop ${stop}")
      endif()
      tx_recover(json result "${FAULT_CLI}" ${again})
      if(result EQUAL 0)
        set(done TRUE)
      else()
        cp_assert_eq("${result}" "${STOPPED}" "stop ${stop} ${again}")
        if(EXISTS "${state}/pending")
          tx_recover(json result "${CLI}" 0)
          cp_assert_eq("${result}" "0" "recovery ${stop} ${again}: ${json}")
        endif()
      endif()
      math(EXPR recoveries "${recoveries} + 1")
    endif()
    cp_assert_absent("${state}/pending" "stop ${stop} ${again}")
    cp_snapshot("${project}" found)
    cp_assert_unchanged("${old_files}" "${found}" "stop ${stop} ${again}")
    math(EXPR again "${again} + 1")
  endwhile()
  if(NOT done)
    message(FATAL_ERROR "The recovery of stop ${stop} has no end.")
  endif()
  math(EXPR stop "${stop} + 1")
endwhile()
if(NOT change_done OR recoveries LESS 30)
  message(FATAL_ERROR "The change did not stop at each step: ${stop}, ${recoveries}")
endif()

# The finished change, its undo, and a digest that is not current.
cp_snapshot("${project}" found)
cp_assert_unchanged("${new_files}" "${found}" "applied")
tx_show(json)
cp_json_assert_eq("${json}" "applied" "checkpoint" "checkpoints" 0 "state")
string(REPEAT "0" 64 zeros)
tx_run(json result "${CLI}" 0 tx "my project" --checkpoint 0001 --recover ${zeros})
cp_expect_error("${result}" "${json}" 4 "stale_preview" "stale_digest" "stale")
tx_recover(json result "${CLI}" 0 --checkpoint 0001)
cp_assert_eq("${result}" "0" "undo: ${json}")
cp_json_assert_eq("${json}" "restored" "undo" "transaction" "state")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "undo")
cp_assert_eq("$ENV{COPPERLINE_TEST_TX_STOP}" "" "environment")

# A person changes a file after the interruption. It stays and is reported, and
# the other files go back. The last stop before the marker has all new files.
tx_start()
math(EXPR late "${stop} - 4")
tx_apply(result ${late})
cp_assert_eq("${result}" "${STOPPED}" "late stop")
file(WRITE "${project}/mini.kicad_sch" "work of a person\n")
tx_show(json)
cp_json_assert_eq("${json}" "1" "unknown" "transaction" "unknown")
cp_json_assert_eq("${json}" "leave_for_review" "file" "transaction" "files" 1
  "recovery")
tx_recover(json result "${CLI}" 0)
cp_assert_eq("${result}" "3" "review: ${json}")
cp_json_assert_off("${json}" "review" "ok")
cp_json_assert_eq("${json}" "review" "review" "transaction" "state")
cp_json_assert_eq("${json}" "mini.kicad_sch" "review" "transaction" "files" 1
  "path")
cp_json_assert_eq("${json}" "0001" "review" "transaction" "files" 1 "stored_as")
cp_json_assert_eq("${json}"
  "copperline tx \"my project\" --checkpoint 0001" "review" "next")
file(READ "${project}/mini.kicad_sch" text)
cp_assert_eq("${text}" "work of a person\n" "the file of a person")
file(READ "${state}/0001/before/0001" text)
cp_assert_eq("${text}" "old root\n" "the old file")
file(READ "${project}/gone.kicad_sch" text)
cp_assert_eq("${text}" "old sheet\n" "the deleted file")
cp_assert_absent("${project}/power" "the new directory")

# The command finds the project when the interruption took the named file.
tx_start()
file(WRITE "${content}/mini.kicad_pro" "{\"new\":1}\n")
set(found FALSE)
foreach(at RANGE 1 40)
  tx_start()
  file(WRITE "${content}/mini.kicad_pro" "{\"new\":1}\n")
  tx_apply(result ${at})
  if(NOT EXISTS "${project}/mini.kicad_pro")
    set(found TRUE)
    break()
  endif()
endforeach()
cp_assert_eq("${found}" "TRUE" "missing project file")
foreach(path IN ITEMS "my project" "my project/mini.kicad_pro"
    "my project/mini.kicad_sch")
  tx_run(json result "${CLI}" 0 tx "${path}")
  cp_assert_eq("${result}" "0" "${path}: ${json}")
  cp_json_assert_eq("${json}" "pending" "${path}" "transaction" "name")
endforeach()
cp_run("${project}" json err result "${CLI}" tx mini.kicad_pro)
cp_assert_eq("${result}" "0" "relative name: ${json}")
tx_recover(json result "${CLI}" 0)
cp_assert_eq("${result}" "0" "missing project file: ${json}")
cp_snapshot("${project}" found)
cp_assert_unchanged("${old_files}" "${found}" "missing project file")

# Refused commands.
file(WRITE "${project}/~mini.kicad_sch.lck" "{}")
tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
cp_expect_error("${result}" "${json}" 2 "invalid_input" "project_open" "lock")
file(REMOVE "${project}/~mini.kicad_sch.lck")
foreach(arguments IN ITEMS "tx" "tx;my project;my project"
    "tx;my project;--recover" "tx;my project;--force"
    "tx;my project;--checkpoint;0001;--checkpoint;0001")
  tx_run(json result "${CLI}" 0 ${arguments})
  cp_expect_error("${result}" "${json}" 2 "invalid_input" "usage"
    "${arguments}")
endforeach()
tx_run(json result "${CLI}" 0 tx missing)
cp_expect_error("${result}" "${json}" 2 "invalid_input" "missing_project"
  "missing")
tx_run(json result "${CLI}" 0 tx "my project" --checkpoint ../content)
cp_expect_error("${result}" "${json}" 2 "invalid_input" "invalid_checkpoint"
  "checkpoint")
tx_run(json result "${CLI}" 0 tx "my project" --recover ${zeros})
cp_expect_error("${result}" "${json}" 2 "invalid_input" "no_transaction"
  "no transaction")
tx_run(json result "${CLI}" 0 tx --help)
cp_assert_eq("${result}" "0" "help")
cp_assert_match("${json}" "does not" "help")

# Two processes. The first one waits at a step with the lock. The second one is
# refused, also at a step where a directory "prepare-1" or "pending" is there, and
# the first one then completes. A preparation of the first one stays.
set(busy 0)
set(recovery_busy 0)
# The start of a process can be slow, so one meeting of each type is sufficient.
foreach(wait RANGE 4 36 4)
  tx_start()
  foreach(number RANGE 1 9)
    file(MAKE_DIRECTORY "${state}/prepare-${number}/before")
  endforeach()
  file(REMOVE "${base}/go")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" "-DCLI=${CLI}" "-DFAULT_CLI=${FAULT_CLI}"
      "-DBASE=${base}" "-DSTATE=${state}"
      -P "${CMAKE_CURRENT_LIST_DIR}/tx_second.cmake"
    COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_WAIT=${wait}"
      "COPPERLINE_TEST_TX_GO=${base}/go" "${FAULT_CLI}" tx-test-apply
      "my project" content
    WORKING_DIRECTORY "${base}" RESULTS_VARIABLE results
    OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  cp_assert_eq("${results}" "0;0" "two processes at ${wait}: ${output}${error}")
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${new_files}" "${found}" "two processes at ${wait}")
  tx_show(json)
  cp_json_assert_type("${json}" "NULL" "two processes" "transaction")
  cp_json_assert_eq("${json}" "applied" "two processes" "checkpoints" 0 "state")
  file(READ "${base}/second.txt" text)
  if("${text}" MATCHES "^transaction_busy")
    math(EXPR busy "${busy} + 1")
  elseif("${text}" MATCHES "transaction_busy")
    math(EXPR recovery_busy "${recovery_busy} + 1")
  endif()
endforeach()
if(busy LESS 1 OR recovery_busy LESS 1)
  message(FATAL_ERROR "The processes did not meet: ${busy}, ${recovery_busy}")
endif()

# Another process completes a change of another file before the first one has the
# lock. The first one then changes nothing, because no preview shows the result.
# A stopped one leaves an open transaction.
foreach(wait RANGE 1 2)
  foreach(stop IN ITEMS 0 9)
    tx_start()
    file(COPY "${project}/" DESTINATION "${base}/other")
    file(WRITE "${base}/other/notes.txt" "other notes\n")
    cp_snapshot("${base}/other" other_files)
    execute_process(
      COMMAND "${CMAKE_COMMAND}" "-DFAULT_CLI=${FAULT_CLI}" "-DBASE=${base}"
        "-DSTOP=${stop}" -P "${CMAKE_CURRENT_LIST_DIR}/tx_other.cmake"
      COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_WAIT=${wait}"
        "COPPERLINE_TEST_TX_GO=${base}/go" "${FAULT_CLI}" tx-test-apply
        "my project" content
      WORKING_DIRECTORY "${base}" RESULTS_VARIABLE results
      OUTPUT_VARIABLE json ERROR_VARIABLE error TIMEOUT 60)
    if("${stop}" STREQUAL "0")
      cp_assert_eq("${results}" "0;4" "other change at ${wait}: ${error}")
      cp_expect_error(4 "${json}" 4 "stale_preview" "project_changed"
        "other change at ${wait}")
      cp_snapshot("${project}" found)
      cp_assert_unchanged("${other_files}" "${found}" "other change at ${wait}")
    else()
      cp_assert_eq("${results}" "0;3" "other stop at ${wait}: ${error}")
      cp_expect_error(3 "${json}" 3 "open_transaction" "transaction_pending"
        "other stop at ${wait}")
      tx_recover(json result "${CLI}" 0)
      cp_snapshot("${project}" found)
      cp_assert_unchanged("${old_files}" "${found}" "other stop at ${wait}")
    endif()
  endforeach()
endforeach()

# KiCad and Git write their history at each time: before a change, while it is
# open, and before its undo. It is no part of the project.
foreach(stop IN ITEMS 0 14)
  tx_start()
  cp_write_history("${project}" one)
  tx_apply(result ${stop})
  if("${stop}" STREQUAL "0")
    cp_assert_eq("${result}" "0" "history")
    tx_show(json)
  else()
    cp_assert_eq("${result}" "${STOPPED}" "history")
  endif()
  file(REMOVE_RECURSE "${project}/.history")
  cp_write_history("${project}" two)
  if("${stop}" STREQUAL "0")
    tx_recover(json result "${CLI}" 0 --checkpoint 0001)
  else()
    tx_recover(json result "${CLI}" 0)
  endif()
  cp_assert_eq("${result}" "0" "history: ${json}")
  file(READ "${project}/.history/objects/20/x.kicad_sch" text)
  cp_assert_eq("${text}" "two\n" "history")
  file(REMOVE_RECURSE "${project}/.history" "${project}/.git")
  cp_snapshot("${project}" found)
  cp_assert_unchanged("${old_files}" "${found}" "history")
endforeach()

# A damaged open transaction blocks each change. The text says how to go on.
tx_start()
file(MAKE_DIRECTORY "${state}/pending")
tx_run(json result "${CLI}" 0 tx "my project")
cp_expect_error("${result}" "${json}" 2 "invalid_input" "damaged_transaction"
  "damaged")
cp_assert_match("${json}" "move the directory of the transaction out" "damaged")
tx_apply(result 0)
cp_assert_eq("${result}" "3" "change with a damaged transaction")
file(RENAME "${state}/pending" "${base}/kept")
tx_apply(result 0)
cp_assert_eq("${result}" "0" "change after the removal")

if(UNIX)
  # A read-only file is refused before the first change.
  tx_start()
  file(CHMOD "${project}/gone.kicad_sch" PERMISSIONS OWNER_READ)
  tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
  cp_expect_error("${result}" "${json}" 2 "invalid_input" "locked_file"
    "read-only")
  cp_assert_absent("${state}" "read-only")

  # The new file has the permission bits of the old one.
  file(CHMOD "${project}/gone.kicad_sch" PERMISSIONS OWNER_READ OWNER_WRITE)
  file(CHMOD "${project}/mini.kicad_sch" PERMISSIONS OWNER_READ OWNER_WRITE
    GROUP_READ GROUP_WRITE)
  tx_apply(result 0)
  cp_assert_eq("${result}" "0" "permission bits")
  execute_process(COMMAND find "${project}/mini.kicad_sch" -perm 660
    OUTPUT_VARIABLE found)
  cp_assert_eq("${found}" "${project}/mini.kicad_sch\n" "permission bits")

  # A link is never followed: the state directory, and the place of a file.
  tx_start()
  file(MAKE_DIRECTORY "${base}/elsewhere")
  cp_require_symlink("${base}/elsewhere" "${state}" "state link")
  tx_run(json result "${FAULT_CLI}" 0 tx-test-apply "my project" content)
  cp_expect_error("${result}" "${json}" 2 "invalid_input"
    "unreadable_transaction" "state link")
  cp_snapshot("${base}/elsewhere" found)
  cp_assert_eq("${found}" "" "state link")
  tx_start()
  tx_apply(result ${late})
  file(REMOVE "${project}/mini.kicad_sch")
  file(WRITE "${base}/elsewhere.txt" "new root\n")
  cp_require_symlink("${base}/elsewhere.txt" "${project}/mini.kicad_sch"
    "file link")
  tx_show(json)
  cp_json_assert_eq("${json}" "unknown" "file link" "transaction" "files" 1
    "place")
endif()
file(REMOVE_RECURSE "${base}")
message(STATUS "installed_tx: ${recoveries} recoveries")
