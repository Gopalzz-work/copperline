# The second process of case_tx.cmake that changes another file. The first one
# waits before it has the lock.
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.3)
execute_process(COMMAND "${CMAKE_COMMAND}" -E env "COPPERLINE_TEST_TX_WAIT=0"
    "COPPERLINE_TEST_TX_STOP=${STOP}" "${FAULT_CLI}" tx-test-apply "my project"
    other
  WORKING_DIRECTORY "${BASE}" RESULT_VARIABLE result OUTPUT_VARIABLE json)
file(TOUCH "${BASE}/go")
if(NOT "${result}" MATCHES "^(0|99)$")
  message(FATAL_ERROR "The other change: ${result} ${json}")
endif()
