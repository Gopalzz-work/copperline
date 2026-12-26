# Divide the tests into the parts 1/<n> to <n>/<n>, which run on different computers.
#
# One Windows job for all tests of the engine needed 912 seconds of tests (Release) and
# 950 (Debug), and one macOS job 723 seconds (Debug), in run 51890938850.
#
# cp_test_part gives each test to one part: the longest test that is left goes to the
# part with the least time. The result depends only on the names of all tests, the
# number of parts and one column of test-seconds.txt. All jobs of one revision have the
# same values: check-junit.cmake requires that the tests of the build are the mandatory
# tests, which are a fixed list. So each test runs in one part, also a new test. Only
# the two tests that install and remove the program run in each part.
#
# Usage, to print the expression for ctest:
#   cmake -DTESTS=<output of ctest --show-only> -DPART=<k>/<n> -DKIND=<column>
#         -P .github/checks/test-parts.cmake
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
set(CP_TEST_BOTH production_install production_cleanup)
set(CP_TEST_SECONDS "${CMAKE_CURRENT_LIST_DIR}/test-seconds.txt")

# The names in the output of ctest --show-only.
function(cp_test_names out_var path)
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

# Set <out_var> to the text of an error, or to nothing.
function(cp_test_part_error out_var part kind)
  set(error "")
  if(NOT "${part}" MATCHES "^([1-9][0-9]?)/([1-9][0-9]?)$" OR CMAKE_MATCH_1 GREATER CMAKE_MATCH_2)
    set(error "PART must be <k>/<n>, not '${part}'")
  else()
    file(STRINGS "${CP_TEST_SECONDS}" header REGEX "^test " LIMIT_COUNT 1)
    separate_arguments(header)
    list(FIND header "${kind}" column)
    if(column LESS 1)
      set(error "KIND must be a column of test-seconds.txt, not '${kind}'")
    endif()
  endif()
  set(${out_var} "${error}" PARENT_SCOPE)
endfunction()

# The tests of one part, without CP_TEST_BOTH. The other arguments are all tests.
function(cp_test_part out_var part kind)
  cp_test_part_error(error "${part}" "${kind}")
  if(error)
    message(FATAL_ERROR "${error}")
  endif()
  string(REPLACE "/" ";" numbers "${part}")
  list(GET numbers 0 wanted)
  list(GET numbers 1 count)
  file(STRINGS "${CP_TEST_SECONDS}" rows REGEX "^[a-z]")
  list(POP_FRONT rows header)
  separate_arguments(header)
  list(FIND header "${kind}" column)
  list(LENGTH header width)
  foreach(row IN LISTS rows)
    separate_arguments(row)
    list(LENGTH row length)
    list(GET row ${column} seconds)
    if(NOT length EQUAL width OR NOT seconds MATCHES "^([0-9]+|-)$")
      message(FATAL_ERROR "test-seconds.txt has a wrong line: ${row}")
    endif()
    list(GET row 0 name)
    set(seconds_${name} "${seconds}")
  endforeach()
  set(tests ${ARGN})
  list(REMOVE_ITEM tests ${CP_TEST_BOTH})
  list(REMOVE_DUPLICATES tests)
  set(order "")
  foreach(name IN LISTS tests)
    if("${seconds_${name}}" MATCHES "^-?$")
      set(seconds_${name} 20)
    endif()
    # Six digits, so that the order of the texts is the order of the times.
    math(EXPR key "1000000 + ${seconds_${name}}")
    list(APPEND order "${key} ${name}")
  endforeach()
  list(SORT order ORDER DESCENDING)
  foreach(number RANGE 1 ${count})
    set(sum_${number} 0)
  endforeach()
  set(result "")
  foreach(entry IN LISTS order)
    string(SUBSTRING "${entry}" 8 -1 name)
    set(least 1)
    foreach(number RANGE 1 ${count})
      if(sum_${number} LESS sum_${least})
        set(least ${number})
      endif()
    endforeach()
    math(EXPR sum_${least} "${sum_${least}} + ${seconds_${name}}")
    if(least EQUAL wanted)
      list(APPEND result "${name}")
    endif()
  endforeach()
  set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  cp_test_names(tests "${TESTS}")
  cp_test_part(names "${PART}" "${KIND}" ${tests})
  if(NOT names)
    message(FATAL_ERROR "Part ${PART} has no test")
  endif()
  list(JOIN names "|" expression)
  list(JOIN CP_TEST_BOTH "|" both)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "^(${both}|${expression})$")
endif()
