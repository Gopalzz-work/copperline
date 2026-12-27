# One client that waits for the answers of the server, as an agent does. Its standard
# output is the input of the server, and OUT is the file with the output of the
# server. It sends the messages of FIRST and waits for the answer with the ID 1. If
# this is a run of TOOL that is not complete, it waits for the time that the server
# gives and asks for the result with inspect_run. It writes the last answer to
# ANSWER. Each other answer is the last one, also a cancelled run.
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${FIRST}" RESULT_VARIABLE sent)
set(id 1)
foreach(at RANGE 1 1100)
  if(NOT sent EQUAL 0)
    message(FATAL_ERROR "The client cannot send a message: ${sent}")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
  file(READ "${OUT}" text)
  if(NOT "\n${text}" MATCHES "\n({\"jsonrpc\":\"2.0\",\"id\":${id},[^\n]*)\n")
    continue()
  endif()
  set(line "${CMAKE_MATCH_1}")
  set(run result structuredContent)
  string(JSON schema ERROR_VARIABLE none GET "${line}" ${run} schema)
  string(JSON tool ERROR_VARIABLE none GET "${line}" ${run} run tool)
  string(JSON state ERROR_VARIABLE none GET "${line}" ${run} run state)
  if(NOT "${schema} ${tool}" STREQUAL "copperline.board-run.v1 ${TOOL}"
      OR NOT "${state}" MATCHES "^(queued|running)$")
    file(WRITE "${ANSWER}" "${line}")
    return()
  endif()
  string(JSON run_id GET "${line}" ${run} run run_id)
  string(JSON poll GET "${line}" ${run} run poll_ms)
  math(EXPR poll "(${poll} + 999) / 1000")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep "${poll}")
  math(EXPR id "${id} + 1")
  string(CONCAT message "{\"jsonrpc\":\"2.0\",\"id\":${id},\"method\":\"tools/call\","
    "\"params\":{\"name\":\"inspect_run\",\"arguments\":{\"run_id\":\"${run_id}\"},${META}}}\n")
  file(WRITE "${ANSWER}.next" "${message}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${ANSWER}.next" RESULT_VARIABLE sent)
endforeach()
message(FATAL_ERROR "The server gave no answer with the ID ${id}")
