# Run the router process tests with the stub program. The variables that change
# Java or Freerouting are not set, except one in each refusal test.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(variables
  FREEROUTING__NETWORK__PROXY_URL FREEROUTING__NETWORK__PROXYURL
  FREEROUTING__NETWORK__NO_PROXY FREEROUTING__NETWORK__NOPROXY
  FREEROUTING__LOGGING__FILE__LOCATION FREEROUTING__LOGGING__FILE__PATTERN
  FREEROUTING__ROUTER__RESULT_JSON FREEROUTING__ROUTER__RESULTJSON
  FREEROUTING__API_SERVER__ENABLED FREEROUTING__MCP_SERVER__ENABLED
  JAVA_TOOL_OPTIONS JDK_JAVA_OPTIONS _JAVA_OPTIONS)
set(unset "--unset=MALLOC_ARENA_MAX")
foreach(name IN LISTS variables)
  list(APPEND unset "--unset=${name}")
endforeach()

function(run_router_tests label)
  cp_make_empty("${WORK}/${label}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env ${unset} ${ARGN}
      "${ROUTER_TESTS}" "${ROUTER_STUB}" "${FIXTURES}/router" "${WORK}/${label}" ${mode}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT "${result}" STREQUAL "0" OR NOT "${output}" MATCHES "PASS: 0 failures")
    message(FATAL_ERROR "${label}: exit ${result}\n${output}")
  endif()
endfunction()

set(programs "${ROUTER_TESTS}")
set(mode "")
run_router_tests(process)
set(mode uncertain)
set(ROUTER_TESTS "${ROUTER_FAULTS}")
run_router_tests(uncertain "COPPERLINE_TEST_STAGE_IDENTITY_FAIL=1" "COPPERLINE_TEST_FAIL_DIR_CLOSE=1")
set(ROUTER_TESTS "${programs}")
set(mode environment)
foreach(name IN LISTS variables)
  run_router_tests("refuse-${name}" "${name}=x")
endforeach()
