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

foreach(at RANGE 1 400)
  if(EXISTS "${STATE}/lock")
    break()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
endforeach()
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.2)
# At a late step, the project already has all new files, so there is no plan.
second("transaction_busy|transaction_pending|invalid_plan" "${FAULT_CLI}" tx-test-apply
  "my project" content)
if(EXISTS "${STATE}/pending")
  execute_process(COMMAND "${CLI}" tx "my project" WORKING_DIRECTORY "${BASE}"
    OUTPUT_VARIABLE json)
  string(JSON digest GET "${json}" transaction digest)
  second("transaction_busy" "${CLI}" tx "my project" --recover "${digest}")
endif()
file(TOUCH "${BASE}/go")
