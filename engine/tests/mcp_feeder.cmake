# Write the files FIRST and SECOND to standard output with a pause. The pause
# lets the server start the operation of the first file. WAIT is in seconds. With
# STARTED, the pause starts when this file exists, at most after 25 seconds. A
# slow computer can need more than the pause to start the operation.
cmake_policy(SET CMP0054 NEW)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${FIRST}"
  RESULT_VARIABLE first)
if(NOT "${STARTED}" STREQUAL "")
  foreach(try RANGE 1 250)
    if(EXISTS "${STARTED}")
      break()
    endif()
    execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 0.1)
  endforeach()
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep "${WAIT}"
  RESULT_VARIABLE pause)
execute_process(COMMAND "${CMAKE_COMMAND}" -E cat "${SECOND}"
  RESULT_VARIABLE second)
if(NOT first EQUAL 0 OR NOT pause EQUAL 0 OR NOT second EQUAL 0)
  message(FATAL_ERROR "feeder failed: ${first} ${pause} ${second}")
endif()
