# The part of the router comparison (#69) that needs no router: the generated
# board is the same on each computer, and the check accepts a recorded result of
# the tscircuit router and refuses a changed one.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")

set(board generated:1:9:2)
function(trial label expected pattern)
  execute_process(COMMAND "${TRIAL}" ${ARGN}
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
  if(NOT "${result}" STREQUAL "${expected}" OR NOT "${output}" MATCHES "${pattern}")
    message(FATAL_ERROR "${label}: exit ${result}\n${output}")
  endif()
endfunction()

trial(job 0 "\"pads\":41,.*\"locked\":2,\"connections\":20" job ${board} "${WORK}" 60000)
file(READ "${WORK}/copperline.dsn" design)
string(REPLACE "\r\n" "\n" design "${design}")
string(SHA256 hash "${design}")
cp_assert_eq("${hash}" "7bf59ba5cb5c13f562934a4c30faeb0b4b6c787e5e41b93988fc7d3c50956221" "the generated board")

trial(missing 1 "router_no_result" check ${board} "${WORK}")
file(READ "${FIXTURES}/router-trial/generated-1-9-2.ses" session)
file(WRITE "${WORK}/copperline.ses" "${session}")
trial(accepted 0 "\"connections\":20,\"unrouted\":0,\"by_zones\":0" check ${board} "${WORK}")
string(REPLACE "(net n4\n" "(net n5\n" changed "${session}")
if("${changed}" STREQUAL "${session}")
  message(FATAL_ERROR "the recorded session has no net n4")
endif()
file(WRITE "${WORK}/copperline.ses" "${changed}")
trial(changed 1 "\"reason\":\"session_short\"" check ${board} "${WORK}")

# Two pairs of the 41 pads are connected without a router.
file(READ "${WORK}/groups.json" groups)
string(JSON connections GET "${groups}" connections)
cp_assert_eq("${connections}" "20" "the number of the missing connections")
string(JSON pads LENGTH "${groups}" groups)
cp_assert_eq("${pads}" "41" "the number of the pads")
string(JSON left GET "${groups}" groups 37)
string(JSON right GET "${groups}" groups 38)
cp_assert_eq("${left}" "${right}" "the group of two connected pads")
string(JSON other GET "${groups}" groups 39)
if("${left}" STREQUAL "${other}")
  message(FATAL_ERROR "pads without a connection are in one group")
endif()

trial(name 1 "invalid_board" job x "${WORK}" 60000)
trial(large 1 "invalid_board" job generated:1:401:2 "${WORK}" 60000)
trial(layers 1 "invalid_board" job generated:1:9:3 "${WORK}" 60000)
trial(time 1 "invalid_timeout" job ${board} "${WORK}" 10)
trial(arguments 2 "usage" job ${board})
