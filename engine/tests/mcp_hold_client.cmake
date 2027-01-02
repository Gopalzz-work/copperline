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
set(pauses 0.02 0.04 0.08 0.16 0.32 0.64)
while(now LESS end)
  file(READ "${OUT}" text)
  string(REGEX MATCHALL "\n" lines "${text}")
  list(LENGTH lines lines)
  if(NOT lines LESS COUNT)
    return()
  endif()
  # A wait uses no processor. Each one is twice as long as the one before, up to a second.
  # So most answers need two or three processes, and a late answer needs about one each second.
  set(pause 1)
  if(pauses)
    list(POP_FRONT pauses pause)
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep "${pause}")
  string(TIMESTAMP now "%s" UTC)
endwhile()
message(FATAL_ERROR "The server gave ${lines} of ${COUNT} answers")
