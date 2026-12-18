# Regression property for CMake script-mode portability. Script mode leaves
# CMP0054 unset on CMake 3.x, so quoted literals that name a variable in scope
# are dereferenced. Require every script-mode helper and test to set CMP0054
# NEW before its first if() and prove the quoted-literal branch still works.
cmake_policy(SET CMP0054 NEW)

foreach(required SOURCE_DIR WORK)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
if(NOT IS_DIRECTORY "${SOURCE_DIR}")
  message(FATAL_ERROR "SOURCE_DIR does not exist: ${SOURCE_DIR}")
endif()

set(base "${WORK}/script-policy")
file(REMOVE_RECURSE "${base}")
file(MAKE_DIRECTORY "${base}")

file(GLOB check_scripts LIST_DIRECTORIES false
  "${SOURCE_DIR}/.github/checks/*.cmake")
file(GLOB test_scripts LIST_DIRECTORIES false
  "${SOURCE_DIR}/engine/tests/*.cmake")
list(SORT check_scripts)
list(SORT test_scripts)
set(all_scripts ${check_scripts} ${test_scripts})

# Included helpers inherit the policy scope of their entry script. The two
# pure data includes have no conditionals of their own.
set(exempt owned_sources.cmake required_cases.cmake test_helpers.cmake
  qualification-canonical.cmake)
set(missing_policy "")
set(late_policy "")
set(checked 0)
foreach(script IN LISTS all_scripts)
  get_filename_component(name "${script}" NAME)
  list(FIND exempt "${name}" exempt_index)
  if(NOT exempt_index EQUAL -1)
  else()
    file(STRINGS "${script}" lines)
    set(first_if 0)
    set(policy_line 0)
    set(lineno 0)
    foreach(line IN LISTS lines)
      math(EXPR lineno "${lineno}+1")
      if(first_if EQUAL 0 AND line MATCHES "^[ \t]*if[ \t]*\\(")
        set(first_if "${lineno}")
      endif()
      if(policy_line EQUAL 0
         AND line MATCHES "^[ \t]*cmake_policy[ \t]*\\([ \t]*SET[ \t]+CMP0054[ \t]+NEW[ \t]*\\)")
        set(policy_line "${lineno}")
      endif()
    endforeach()
    if(policy_line EQUAL 0)
      list(APPEND missing_policy "${name}")
    elseif(NOT first_if EQUAL 0 AND policy_line GREATER first_if)
      list(APPEND late_policy "${name}:policy=${policy_line},first_if=${first_if}")
    endif()
    math(EXPR checked "${checked}+1")
  endif()
endforeach()

if(NOT missing_policy STREQUAL "")
  message(FATAL_ERROR
    "Script-mode CMake files missing cmake_policy(SET CMP0054 NEW): ${missing_policy}")
endif()
if(NOT late_policy STREQUAL "")
  message(FATAL_ERROR
    "Script-mode CMake files set CMP0054 NEW after their first if(): ${late_policy}")
endif()
if(checked LESS 30)
  message(FATAL_ERROR "Too few script-mode CMake files were checked: ${checked}")
endif()

# Behavioral proof: variables named supported and ok collide with the quoted
# literals on CMake 3.x when CMP0054 is not explicitly NEW.
file(WRITE "${base}/probe.cmake" "cmake_policy(SET CMP0054 NEW)
set(supported \"inspect_project;inspect_sheets;inspect_part;inspect_net\")
set(ok FALSE)
set(compat \"supported\")
set(symbols_status \"ok\")
if(compat STREQUAL \"supported\" AND symbols_status STREQUAL \"ok\")
  message(STATUS \"PASS quoted literals\")
else()
  message(FATAL_ERROR \"quoted literal collision\")
endif()
")
execute_process(
  COMMAND "${CMAKE_COMMAND}" -P "${base}/probe.cmake"
  RESULT_VARIABLE probe_res
  OUTPUT_VARIABLE probe_out
  ERROR_VARIABLE probe_err
  TIMEOUT 30)
if(NOT probe_res EQUAL 0 OR NOT probe_out MATCHES "PASS quoted literals")
  message(FATAL_ERROR
    "CMP0054 NEW probe failed: exit=${probe_res} out=${probe_out} err=${probe_err}")
endif()

file(WRITE "${base}/proofs.json"
  "{\"ok\":true,\"files\":${checked},\"missing_policy\":0,\"late_policy\":0}\n")
message(STATUS "PASS unit_script_policy (${checked} script-mode CMake files): ${base}/proofs.json")
