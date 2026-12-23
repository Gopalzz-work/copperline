# The part of the router comparison (#69) that needs no router.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

function(trial label expected pattern)
  execute_process(COMMAND "${TRIAL}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT "${result}" STREQUAL "${expected}" OR NOT "${output}" MATCHES "${pattern}")
    message(FATAL_ERROR "${label}: exit ${result}\n${output}")
  endif()
endfunction()

trial(job 0 "\"ok\":true" job generated:1:9:2 "${WORK}" 60000)
trial(missing 1 "router_no_result" check generated:1:9:2 "${WORK}")
