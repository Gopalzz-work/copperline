get_filename_component(_CP_TEST_ROOT_MODULE_DIR
  "${CMAKE_CURRENT_LIST_FILE}" DIRECTORY)

function(copperline_test_root_guard action root build_dir)
  if(WIN32)
    execute_process(
      COMMAND powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass
        -File "${_CP_TEST_ROOT_MODULE_DIR}/fixture_guard.ps1"
        -Action "${action}" -Path "${root}" -BuildDir "${build_dir}"
      RESULT_VARIABLE guard_result
      OUTPUT_VARIABLE guard_output
      ERROR_VARIABLE guard_error)
  else()
    execute_process(
      COMMAND /bin/sh "${_CP_TEST_ROOT_MODULE_DIR}/fixture_guard.sh"
        "${action}" "${root}" "${build_dir}"
      RESULT_VARIABLE guard_result
      OUTPUT_VARIABLE guard_output
      ERROR_VARIABLE guard_error)
  endif()
  if(NOT guard_result EQUAL 0)
    message(FATAL_ERROR
      "Test root guard ${action} failed for ${root}: ${guard_output}${guard_error}")
  endif()
endfunction()
