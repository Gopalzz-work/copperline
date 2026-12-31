# Write the files FIRST and SECOND to standard output with a pause. The pause
# lets the server start the operation of the first file. WAIT is in seconds.
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${FIRST}"
  RESULT_VARIABLE first)
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep "${WAIT}"
  RESULT_VARIABLE pause)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${SECOND}"
  RESULT_VARIABLE second)
if(NOT first EQUAL 0 OR NOT pause EQUAL 0 OR NOT second EQUAL 0)
  message(FATAL_ERROR "feeder failed: ${first} ${pause} ${second}")
endif()
