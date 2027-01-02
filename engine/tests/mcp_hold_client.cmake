# One client that sends the messages of FIRST and keeps its output open until the server
# gave COUNT lines in OUT. So the time that the server has after the end of its input
# is not the time for the calls.
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${FIRST}" RESULT_VARIABLE sent)
if(NOT sent EQUAL 0)
  message(FATAL_ERROR "The client cannot send its messages: ${sent}")
endif()
# The caller stops both programs after 120 seconds, and the message must come before that.
string(TIMESTAMP start "%s" UTC)
set(now "${start}")
math(EXPR end "${start} + 100")
math(EXPR quick "${start} + 1")
while(now LESS end)
  file(READ "${OUT}" text)
  string(REGEX MATCHALL "\n" lines "${text}")
  list(LENGTH lines lines)
  if(NOT lines LESS COUNT)
    return()
  endif()
  # Most answers come at once. A process that only waits needs more time than they do, above
  # all on Windows, so it starts only after the first second.
  if(now GREATER quick)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
  endif()
  string(TIMESTAMP now "%s" UTC)
endwhile()
message(FATAL_ERROR "The server gave ${lines} of ${COUNT} answers")
