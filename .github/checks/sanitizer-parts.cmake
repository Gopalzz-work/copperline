# The parts of the tests in the sanitizer jobs and in the coverage jobs.
#
# The coverage jobs have two fixed parts. Part 1 has the unit tests and the installed
# tests in the list below. Part 2 has all other tests.
#
# The jobs with ASan and with TSan have the parts 1/<n> to <n>/<n>. The tests come
# from the build, and their times from test-times.txt. The longest test that is left
# goes to the part with the least time. A test without a time gets 20 seconds. So
# each test is in one part only, also a new test, and each job finds the same parts.
# A wrong time makes one part longer, but no test is lost.
#
# Only the two tests that install and remove the program run in all jobs, because
# each job has its own computer.
# Usage, to print the expression for ctest:
#   cmake -DPRINT=ON [-DPART=<k>/<n> -DKIND=asan|tsan -DTESTS=<ctest --show-only>]
#         -P .github/checks/sanitizer-parts.cmake
# Usage, to write the times in the form of ctest, which then starts the longest
# test first:
#   cmake -DCOSTS=<file> -DKIND=asan|tsan -P .github/checks/sanitizer-parts.cmake
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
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
set(CP_SANITIZER_TIMES "${CMAKE_CURRENT_LIST_DIR}/test-times.txt")

# Set time_<test> to the seconds with this sanitizer, and names to all tests.
macro(cp_sanitizer_times kind)
  if("${kind}" STREQUAL "asan")
    set(column 1)
  elseif("${kind}" STREQUAL "tsan")
    set(column 2)
  else()
    message(FATAL_ERROR "KIND must be asan or tsan, not '${kind}'")
  endif()
  file(STRINGS "${CP_SANITIZER_TIMES}" rows REGEX "^[a-z]")
  set(names "")
  foreach(row IN LISTS rows)
    if(NOT row MATCHES "^([a-z][a-z0-9_]*) ([0-9]+) ([0-9]+)$")
      message(FATAL_ERROR "test-times.txt has a wrong line: ${row}")
    endif()
    list(APPEND names "${CMAKE_MATCH_1}")
    string(REPLACE " " ";" row "${row}")
    list(GET row ${column} time_${CMAKE_MATCH_1})
  endforeach()
endmacro()

# The tests of one part. The other arguments are all tests of the build.
function(cp_sanitizer_part out_var part kind)
  if(NOT part MATCHES "^([1-9][0-9]?)/([1-9][0-9]?)$")
    message(FATAL_ERROR "PART must be <k>/<n>, not '${part}'")
  endif()
  set(wanted "${CMAKE_MATCH_1}")
  set(count "${CMAKE_MATCH_2}")
  if(wanted GREATER count)
    message(FATAL_ERROR "PART ${part} is more than the number of parts")
  endif()
  cp_sanitizer_times("${kind}")
  set(tests ${ARGN})
  list(REMOVE_ITEM tests ${CP_SANITIZER_BOTH})
  list(REMOVE_DUPLICATES tests)
  set(order "")
  foreach(test IN LISTS tests)
    if(NOT test MATCHES "^[A-Za-z0-9_-]+$")
      message(FATAL_ERROR "A test name is not usable in an expression: ${test}")
    endif()
    if("${time_${test}}" STREQUAL "")
      set(time_${test} 20)
    endif()
    # Six digits, so that the order of the texts is the order of the times.
    math(EXPR key "1000000 + ${time_${test}}")
    list(APPEND order "${key} ${test}")
  endforeach()
  list(SORT order ORDER DESCENDING)
  foreach(number RANGE 1 ${count})
    set(sum_${number} 0)
  endforeach()
  set(selected "")
  foreach(entry IN LISTS order)
    string(SUBSTRING "${entry}" 8 -1 test)
    set(least 1)
    foreach(number RANGE 1 ${count})
      if(sum_${number} LESS sum_${least})
        set(least ${number})
      endif()
    endforeach()
    math(EXPR sum_${least} "${sum_${least}} + ${time_${test}}")
    if(least EQUAL wanted)
      list(APPEND selected "${test}")
    endif()
  endforeach()
  set(${out_var} "${selected}" PARENT_SCOPE)
  set(${out_var}_seconds "${sum_${wanted}}" PARENT_SCOPE)
endfunction()

# The names in the output of ctest --show-only.
function(cp_sanitizer_all_tests out_var path)
  if("${path}" STREQUAL "" OR NOT EXISTS "${path}")
    message(FATAL_ERROR "The list of all tests is missing: ${path}")
  endif()
  file(STRINGS "${path}" names REGEX "^ *Test +#[0-9]+: ")
  list(TRANSFORM names REPLACE "^ *Test +#[0-9]+: *([^ ]+).*$" "\\1")
  if(NOT names)
    message(FATAL_ERROR "The list of all tests is empty: ${path}")
  endif()
  set(${out_var} "${names}" PARENT_SCOPE)
endfunction()

if(PRINT)
  set(expression "${CP_SANITIZER_PART_1}")
  if(DEFINED PART)
    cp_sanitizer_all_tests(all_tests "${TESTS}")
    cp_sanitizer_part(selected "${PART}" "${KIND}" ${all_tests})
    if(NOT selected)
      message(FATAL_ERROR "Part ${PART} has no test")
    endif()
    list(JOIN selected "|" expression)
    set(expression "^(${expression})$")
  endif()
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${expression}")
elseif(DEFINED COSTS)
  cp_sanitizer_times("${KIND}")
  set(text "")
  foreach(name IN LISTS names)
    string(APPEND text "${name} 1 ${time_${name}}\n")
  endforeach()
  file(WRITE "${COSTS}" "${text}---\n")
endif()
