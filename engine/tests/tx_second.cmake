# The second process of case_tx.cmake. It starts when the first one has the lock.
# Each command that changes something must be refused. Then the first one goes on.
# FREE: the first process does not wait, so it can complete at each moment.
cmake_policy(SET CMP0054 NEW)
function(second reason)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_WAIT=0"
      ${ARGN}
    WORKING_DIRECTORY "${BASE}" RESULT_VARIABLE result OUTPUT_VARIABLE json
    TIMEOUT 20)
  string(JSON found ERROR_VARIABLE none GET "${json}" error reason)
  if("${result}" STREQUAL "0" OR NOT "${found}" MATCHES "^(${reason})$")
    file(TOUCH "${BASE}/go")
    message(FATAL_ERROR "The second process: ${result} ${json}")
  endif()
  file(APPEND "${BASE}/second.txt" "${found}\n")
endfunction()

# OPEN: the first one waits with an open transaction, so wait for that also when
# it is slow.
set(sign lock)
if(OPEN)
  set(sign pending)
endif()
foreach(at RANGE 1 400)
  if(EXISTS "${STATE}/${sign}")
    break()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
endforeach()
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.2)
# The second one reads the project before it looks for "pending", and it takes the
# lock last. The first one moves files only after "pending" is there.
if(FREE)
  # Each moment is possible: before "pending", with it, and after the end, when
  # the project already has all new files, so there is no plan. The files can also
  # move after the second one looked for "pending". Then a file goes away while
  # that one reads it (unreadable_project), before it compares the hashes
  # (project_changed), or before it examines the rights (locked_file).
  string(CONCAT refusals "transaction_busy|transaction_pending|invalid_plan"
    "|unreadable_project|project_changed|locked_file")
elseif(OPEN)
  # "pending" stays until "go". A slow first one can still move files before its
  # step, so a file can go away while the second one reads it.
  set(refusals "transaction_pending|unreadable_project")
else()
  # No file moves before "pending", so only the lock refuses the second one.
  set(refusals "transaction_busy")
endif()
second("${refusals}" "${FAULT_CLI}" tx-test-apply "my project" content)
# FINISH is empty or a moment: "show" or "recover". The first process then
# completes its transaction just before that command, as a slow one can do. With
# "look<n>", it completes at the moment n of the report: 1 is before the first
# list, 2 is after the look for "pending", 3 is before the open, and 4 is after it.
function(finish_before moment)
  if(NOT "${FINISH}" STREQUAL "${moment}")
    return()
  endif()
  file(TOUCH "${BASE}/go")
  foreach(at RANGE 1 400)
    if(NOT EXISTS "${STATE}/pending")
      return()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
  endforeach()
  message(FATAL_ERROR "The first process did not complete")
endfunction()

# Ask for the report. The answer is "transaction" or "nothing_to_show" with the
# completed checkpoint. Each other result is a failure, also "no_transaction" and
# "transaction_busy", because this change has fewer steps than the report has
# attempts, and "damaged_transaction", because the journal is good at each moment.
function(show_transaction answer_var digest_var)
  set(program "${CLI}")
  if("${FINISH}" MATCHES "^look([1-4])$")
    set(program "${CMAKE_COMMAND}" -E env
      "COPPERLINE_TEST_TX_LOOK=${CMAKE_MATCH_1}"
      "COPPERLINE_TEST_TX_GO=${BASE}/go" "${FAULT_CLI}")
  endif()
  execute_process(COMMAND ${program} tx "my project" WORKING_DIRECTORY "${BASE}"
    RESULT_VARIABLE result OUTPUT_VARIABLE json TIMEOUT 20)
  string(JSON schema ERROR_VARIABLE none GET "${json}" schema)
  string(JSON ok ERROR_VARIABLE none GET "${json}" ok)
  string(JSON type ERROR_VARIABLE none TYPE "${json}" transaction)
  string(JSON digest ERROR_VARIABLE none GET "${json}" transaction digest)
  string(JSON error ERROR_VARIABLE none TYPE "${json}" error)
  string(JSON done ERROR_VARIABLE none GET "${json}" checkpoints 0 state)
  set(head "${result} ${schema} ${ok} ${type} ${error}")
  set(answer "invalid")
  if("${head}" STREQUAL "0 copperline.tx.v1 ON OBJECT NULL"
      AND "${digest}" MATCHES "^[0-9a-f]+$")
    set(answer "transaction")
  elseif("${head} ${done}" STREQUAL "0 copperline.tx.v1 ON NULL NULL applied")
    set(answer "nothing_to_show")
  endif()
  # The first process waits with the open transaction, or it completed before.
  set(permitted "transaction")
  if("${FINISH}" MATCHES "^(show|look[1-4])$")
    set(permitted "nothing_to_show")
  elseif(FREE)
    set(permitted "transaction|nothing_to_show")
  endif()
  if(NOT "${answer}" MATCHES "^(${permitted})$")
    file(TOUCH "${BASE}/go")
    message(FATAL_ERROR "The report, not ${permitted}: ${result} ${json}")
  endif()
  set(${answer_var} "${answer}" PARENT_SCOPE)
  set(${digest_var} "${digest}" PARENT_SCOPE)
endfunction()

# If the first process completed its transaction, there is nothing to recover,
# and only then is that a permitted answer.
if(EXISTS "${STATE}/pending")
  finish_before(show)
  show_transaction(shown digest)
  if("${shown}" STREQUAL "transaction")
    finish_before(recover)
    foreach(at RANGE 1 100)
      second("transaction_busy|no_transaction" "${CLI}" tx "my project"
        --recover "${digest}")
      file(STRINGS "${BASE}/second.txt" answers)
      list(GET answers -1 answer)
      # The completed process keeps the lock until it ends.
      if("${FINISH}" STREQUAL "" OR answer STREQUAL "no_transaction")
        break()
      endif()
      execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
    endforeach()
  else()
    set(answer "no_transaction")
    file(APPEND "${BASE}/second.txt" "${shown}\n")
  endif()
  if(answer STREQUAL "no_transaction" AND EXISTS "${STATE}/pending")
    file(TOUCH "${BASE}/go")
    message(FATAL_ERROR "The open transaction was not found")
  endif()
endif()
file(TOUCH "${BASE}/go")
