# The two parts of the tests in the sanitizer jobs and in the coverage jobs.
#
# One sanitizer job for all tests needed 18.7 to 31.8 of its 35 minutes. The same
# tests needed 1.7 times more processor time on the slowest runner, and four tests
# ran at a time in each run. The times of the coverage are in verify.yml.
#
# Part 1 has the unit tests and the installed tests in this list. Part 2 has all
# other tests. So each test is in one part only, also a new test. The list makes
# the two parts equally long with ASan (run 51697430415: 3530 and 3600 seconds).
# Only the two tests that install and remove the program run in both jobs, because
# each job has its own computer.
# Usage, to print the expression for ctest:
#   cmake -DPRINT=ON -P .github/checks/sanitizer-parts.cmake
cmake_policy(SET CMP0054 NEW)
set(CP_SANITIZER_INSTALLED_1
  installed_board_faults
  installed_part_import
  installed_requirements_cli
  installed_review
  installed_stock
  installed_tool_refusals
  installed_tool_session
  installed_tx)
set(CP_SANITIZER_BOTH production_install production_cleanup)
list(JOIN CP_SANITIZER_INSTALLED_1 "|" CP_SANITIZER_PART_1)
set(CP_SANITIZER_PART_1
  "^((unit|fuzz|circuit|json)_.*|${CP_SANITIZER_PART_1})$")
if(PRINT)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${CP_SANITIZER_PART_1}")
endif()
