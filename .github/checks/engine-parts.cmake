# Divide the tests of the engine into parts that run on different computers.
#
# One Windows job for all tests needed 912 seconds of tests (Release) and 950 (Debug),
# and one macOS job 723 seconds (Debug), in run 51890938850.
#
# cp_engine_part gives each test to one part. The result depends only on the names of
# all tests, the number of parts and engine-costs.txt. All jobs of one revision have
# the same three values: check-junit.cmake requires that the tests of the build are
# the mandatory tests, which are a fixed list. So each test runs in one part, also a
# new test. Only the two tests that install and remove the program run in each part.
#
# Usage, to print the expression for ctest:
#   cmake -DTESTS=<list of ctest --show-only> -DPARTS=<number> -DPART=<1..number>
#         -DCOLUMN=<column of engine-costs.txt, 1..4> -P .github/checks/engine-parts.cmake
cmake_policy(SET CMP0054 NEW)
cmake_policy(SET CMP0057 NEW)
set(CP_ENGINE_BOTH production_install production_cleanup)
set(CP_ENGINE_COSTS "${CMAKE_CURRENT_LIST_DIR}/engine-costs.txt")

# The names in a list of ctest --show-only.
function(cp_engine_tests out_var path)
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

# The tests of one part, without CP_ENGINE_BOTH. The longest test goes first, and each
# test goes to the part that has the least work.
function(cp_engine_part out_var tests parts part column)
  if(NOT "${parts}" MATCHES "^[1-9]$" OR NOT "${part}" MATCHES "^[1-9]$"
      OR part GREATER parts OR NOT "${column}" MATCHES "^[1-4]$")
    message(FATAL_ERROR "Not a part: ${part} of ${parts}, column ${column}")
  endif()
  file(STRINGS "${CP_ENGINE_COSTS}" lines REGEX "^[a-z]")
  foreach(line IN LISTS lines)
    separate_arguments(line)
    list(GET line 0 name)
    list(GET line ${column} cost_${name})
  endforeach()
  set(order "")
  foreach(name IN LISTS tests)
    if(name IN_LIST CP_ENGINE_BOTH)
      continue()
    endif()
    # A test without a time gets 1 second.
    if("${cost_${name}}" STREQUAL "" OR cost_${name} LESS 1)
      set(cost_${name} 1)
    endif()
    math(EXPR key "100000 - ${cost_${name}}")
    list(APPEND order "${key} ${name}")
  endforeach()
  list(SORT order)
  foreach(number RANGE 1 ${parts})
    set(work_${number} 0)
  endforeach()
  set(result "")
  foreach(name IN LISTS order)
    string(REGEX REPLACE "^[0-9]+ " "" name "${name}")
    set(least 1)
    foreach(number RANGE 1 ${parts})
      if(work_${number} LESS work_${least})
        set(least ${number})
      endif()
    endforeach()
    math(EXPR work_${least} "${work_${least}} + ${cost_${name}}")
    if(least EQUAL part)
      list(APPEND result "${name}")
    endif()
  endforeach()
  set(${out_var} "${result}" PARENT_SCOPE)
endfunction()

if(CMAKE_SCRIPT_MODE_FILE STREQUAL CMAKE_CURRENT_LIST_FILE)
  cp_engine_tests(tests "${TESTS}")
  cp_engine_part(names "${tests}" "${PARTS}" "${PART}" "${COLUMN}")
  if(NOT names)
    message(FATAL_ERROR "Part ${PART} of ${PARTS} has no test")
  endif()
  list(JOIN names "|" expression)
  list(JOIN CP_ENGINE_BOTH "|" both)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "^(${both}|${expression})$")
endif()
