# One client that sends the messages of FIRST and keeps its output open until the server
# gave COUNT lines in OUT. So the time that the server has after the end of its input
# is not the time for the calls.
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${FIRST}" RESULT_VARIABLE sent)
if(NOT sent EQUAL 0)
  message(FATAL_ERROR "The client cannot send its messages: ${sent}")
endif()
foreach(at RANGE 1 2200)
  file(READ "${OUT}" text)
  string(REGEX MATCHALL "\n" lines "${text}")
  list(LENGTH lines lines)
  if(NOT lines LESS COUNT)
    return()
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.05)
endforeach()
message(FATAL_ERROR "The server gave ${lines} of ${COUNT} answers")
