# The second process of case_tx.cmake. It starts when the first one has the lock.
# Each command that changes something must be refused. Then the first one goes on.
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
# At a late step, the project already has all new files, so there is no plan.
second("transaction_busy|transaction_pending|invalid_plan" "${FAULT_CLI}" tx-test-apply
  "my project" content)
# FINISH is empty or a moment: "show" or "recover". The first process then
# completes its transaction just before that command, as a slow one can do.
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

# The first process can be slow and complete its transaction at this moment. Then
# there is nothing to recover, and only then is that a permitted answer.
if(EXISTS "${STATE}/pending")
  finish_before(show)
  execute_process(COMMAND "${CLI}" tx "my project" WORKING_DIRECTORY "${BASE}"
    OUTPUT_VARIABLE json)
  string(JSON digest ERROR_VARIABLE none GET "${json}" transaction digest)
  if(none STREQUAL "NOTFOUND")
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
    file(APPEND "${BASE}/second.txt" "nothing_to_show\n")
  endif()
  if(answer STREQUAL "no_transaction" AND EXISTS "${STATE}/pending")
    file(TOUCH "${BASE}/go")
    message(FATAL_ERROR "The open transaction was not found: ${json}")
  endif()
endif()
file(TOUCH "${BASE}/go")
