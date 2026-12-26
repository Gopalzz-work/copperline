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
# The position of the first line of each kind. The text has a line end before its
# first line, so each line starts after one. A loop over all lines of all scripts
# needed most of the time of this test.
function(cp_policy_state out_var script)
  file(READ "${script}" text)
  string(PREPEND text "\n")
  foreach(kind "first_if=if[ \t]*[(]"
      "policy=cmake_policy[ \t]*[(][ \t]*SET[ \t]+CMP0054[ \t]+NEW[ \t]*[)]")
    string(REGEX MATCH "^([a-z_]+)=(.*)$" kind "${kind}")
    set(name "${CMAKE_MATCH_1}")
    string(REGEX MATCH "\n[ \t]*${CMAKE_MATCH_2}" found "${text}")
    set(${name} -1)
    if(NOT found STREQUAL "")
      string(FIND "${text}" "${found}" ${name})
    endif()
  endforeach()
  set(state good)
  if(policy EQUAL -1)
    set(state missing)
  elseif(NOT first_if EQUAL -1 AND policy GREATER first_if)
    set(state "policy at character ${policy}, first if at character ${first_if}")
  endif()
  set(${out_var} "${state}" PARENT_SCOPE)
endfunction()
set(policy_text "cmake_policy(SET CMP0054 NEW)\n")
foreach(proof "good=# if(\n ${policy_text}if(A)\n" "good=${policy_text}" "missing=if(A)\n"
    "missing=# ${policy_text}" "policy=set(a b)\n  if (A)\n${policy_text}")
  string(REGEX MATCH "^([a-z]+)=(.*)$" proof "${proof}")
  set(expected "${CMAKE_MATCH_1}")
  file(WRITE "${base}/policy.cmake" "${CMAKE_MATCH_2}")
  cp_policy_state(state "${base}/policy.cmake")
  if(NOT state MATCHES "^${expected}")
    message(FATAL_ERROR "The policy check gives '${state}', not '${expected}': ${proof}")
  endif()
endforeach()
foreach(script IN LISTS all_scripts)
  get_filename_component(name "${script}" NAME)
  list(FIND exempt "${name}" exempt_index)
  if(NOT exempt_index EQUAL -1)
  else()
    cp_policy_state(state "${script}")
    if(state STREQUAL "missing")
      list(APPEND missing_policy "${name}")
    elseif(NOT state STREQUAL "good")
      list(APPEND late_policy "${name}:${state}")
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

# Windows and macOS give two names that differ only in capital letters one file.
file(GLOB_RECURSE names LIST_DIRECTORIES false RELATIVE "${SOURCE_DIR}"
  "${SOURCE_DIR}/docs/*" "${SOURCE_DIR}/engine/*" "${SOURCE_DIR}/fixtures/*"
  "${SOURCE_DIR}/.github/*" "${SOURCE_DIR}/.agents/*")
file(GLOB root_names LIST_DIRECTORIES false RELATIVE "${SOURCE_DIR}"
  "${SOURCE_DIR}/*")
list(APPEND names ${root_names})
list(TRANSFORM names TOLOWER)
list(LENGTH names name_count)
list(REMOVE_DUPLICATES names)
list(LENGTH names different_count)
if(NOT name_count EQUAL different_count OR name_count LESS 500)
  message(FATAL_ERROR
    "Some of ${name_count} files have names that differ only in capital letters: ${different_count} different names")
endif()

# Tests run at the same time. A test program with a fixed name in the common
# directory for temporary files must be the only one with that name. CMake scripts
# have their own directory (unit_test_parts).
function(cp_temporary_names out_var)
  set(places "")
  foreach(source IN LISTS ARGN)
    file(READ "${source}" text)
    if(NOT text MATCHES "cp_platform_temp_directory[(]")
      continue()
    endif()
    string(REGEX MATCHALL "\"copperline-[a-z-]+-(unit|faults)\"" found "${text}")
    get_filename_component(name "${source}" NAME)
    if(found STREQUAL "" AND NOT name STREQUAL "test_expectation.c")
      list(APPEND places "none:${name}" "none:${name}")
    endif()
    list(APPEND places ${found})
  endforeach()
  set(${out_var} "${places}" PARENT_SCOPE)
endfunction()
file(GLOB programs "${SOURCE_DIR}/engine/tests/*.c")
cp_temporary_names(places ${programs})
list(LENGTH places place_count)
list(REMOVE_DUPLICATES places)
list(LENGTH places different_count)
if(NOT place_count EQUAL different_count OR place_count LESS 9)
  message(FATAL_ERROR "Two test programs have one temporary name: ${places}")
endif()
file(WRITE "${base}/other.c" "cp_platform_temp_directory(root); \"copperline-tx-unit\"\n")
cp_temporary_names(places ${programs} "${base}/other.c")
list(LENGTH places place_count)
list(REMOVE_DUPLICATES places)
list(LENGTH places different_count)
if(place_count EQUAL different_count)
  message(FATAL_ERROR "A repeated temporary name is not found.")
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

# Regression property for parallel KiCad programs. KiCad keeps a lock file in the
# temporary directory and writes a warning when that file is not complete. Two
# tests must not share that directory, also when the caller's directory has a
# lock file without content.
if(NOT WIN32)
  set(lock "org.kicad.kicad/instances/kicad-cli-10.0")
  file(WRITE "${base}/shared/${lock}" "")
  set(tmp_dirs "")
  foreach(name IN ITEMS first second)
    file(WRITE "${base}/case_${name}.cmake" "cmake_policy(SET CMP0054 NEW)
include(\"${SOURCE_DIR}/engine/tests/test_helpers.cmake\")
execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E environment
  OUTPUT_VARIABLE values)
if(NOT values MATCHES \"(^|\n)TMPDIR=([^\n]*)\")
  message(FATAL_ERROR \"no TMPDIR in a child\")
endif()
file(WRITE \"${base}/${name}.txt\" \"\${CMAKE_MATCH_2}\")
")
    execute_process(
      COMMAND "${CMAKE_COMMAND}" -E env "TMPDIR=${base}/shared"
        "${CMAKE_COMMAND}" "-DWORK=${base}/work" -P "${base}/case_${name}.cmake"
      RESULT_VARIABLE tmp_res
      ERROR_VARIABLE tmp_err
      TIMEOUT 30)
    if(NOT tmp_res EQUAL 0)
      message(FATAL_ERROR "temporary directory probe ${name}: ${tmp_err}")
    endif()
    file(READ "${base}/${name}.txt" tmp_dir)
    if(NOT IS_DIRECTORY "${tmp_dir}" OR EXISTS "${tmp_dir}/${lock}")
      message(FATAL_ERROR "test ${name} has no private temporary directory: ${tmp_dir}")
    endif()
    list(APPEND tmp_dirs "${tmp_dir}")
  endforeach()
  list(REMOVE_DUPLICATES tmp_dirs)
  list(LENGTH tmp_dirs tmp_count)
  if(NOT tmp_count EQUAL 2)
    message(FATAL_ERROR "two tests share a temporary directory: ${tmp_dirs}")
  endif()
endif()

# Regression property for a command that needs more time than the others. The
# limit that a case sets applies until the case unsets it. The usual limit is 30
# seconds, and the sweep over all stock libraries has a longer one. The two commands
# after the first one need more time than its limit, so an old limit stops them.
file(WRITE "${base}/case_limit.cmake" "cmake_policy(SET CMP0054 NEW)
include(\"${SOURCE_DIR}/engine/tests/test_helpers.cmake\")
foreach(limit IN ITEMS 1 20)
  set(CP_RUN_TIMEOUT \"\${limit}\")
  cp_run(\"${base}\" out err short_\${limit} \"\${CMAKE_COMMAND}\" -E sleep 1.5)
  unset(CP_RUN_TIMEOUT)
endforeach()
cp_run(\"${base}\" out err usual \"\${CMAKE_COMMAND}\" -E sleep 1.5)
if(short_1 EQUAL 0 OR NOT short_20 EQUAL 0 OR NOT usual EQUAL 0)
  message(FATAL_ERROR \"limit 1: \${short_1}, limit 20: \${short_20}, usual: \${usual}\")
endif()
")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DWORK=${base}/limit-work"
    -P "${base}/case_limit.cmake"
  RESULT_VARIABLE limit_res
  ERROR_VARIABLE limit_err
  TIMEOUT 60)
if(NOT limit_res EQUAL 0)
  message(FATAL_ERROR "time limit of one command: ${limit_err}")
endif()
file(READ "${SOURCE_DIR}/engine/tests/test_helpers.cmake" limit_text)
if(NOT limit_text MATCHES "\n  set\\(limit 30\\)")
  message(FATAL_ERROR "the usual limit of a command is not 30 seconds")
endif()
file(READ "${SOURCE_DIR}/engine/tests/case_real_part_evidence.cmake" limit_text)
string(REPLACE "\r" "" limit_text "${limit_text}")
if(NOT limit_text MATCHES "set\\(CP_RUN_TIMEOUT 200\\)\ncp_run\\([^\n]*SWEEP_EXE[^\n]*\nunset\\(CP_RUN_TIMEOUT\\)")
  message(FATAL_ERROR "the sweep has no time limit of its own")
endif()

# The maintainer permitted memset in cp_zero_bytes and memcpy in cp_copy_bytes on
# 2026-12-26 (docs/manual-review-c11.md). No other place in the engine can switch off
# the check for these functions. A mark without a name, or with a pattern or a group
# of the analyzer, would also do that.
function(cp_buffer_marks out_var)
  set(check "clang-analyzer-security[.]insecureAPI[.]DeprecatedOrUnsafeBufferHandling")
  set(problems "")
  foreach(path IN LISTS ARGN)
    file(READ "${path}" text)
    string(REPLACE "\r" "" text "${text}")
    get_filename_component(name "${path}" NAME)
    if(name STREQUAL "text.c")
      foreach(call IN ITEMS "memset[(]object, 0, size[)]" "memcpy[(]to, from, size[)]")
        set(place "    // NOLINTNEXTLINE[(]${check}[)]\n    [(]void[)]${call};\n")
        string(REGEX MATCHALL "${place}" found "${text}")
        string(REGEX REPLACE "[^\n]" "" found "${found}")
        string(LENGTH "${found}" lines)
        if(NOT lines EQUAL 2)
          list(APPEND problems "text.c does not have one permitted call: ${call}")
        endif()
        string(REGEX REPLACE "${place}" "" text "${text}")
      endforeach()
    endif()
    if(text MATCHES "NOLINT[A-Z]*([^A-Z(]|$)"
        OR text MATCHES "NOLINT[A-Z]*[(][^)]*(clang-analyzer|insecureAPI|[*])")
      list(APPEND problems "${name} has a mark for the buffer check")
    endif()
  endforeach()
  set(${out_var} "${problems}" PARENT_SCOPE)
endfunction()
file(GLOB_RECURSE engine_sources LIST_DIRECTORIES false
  "${SOURCE_DIR}/engine/src/*.[ch]" "${SOURCE_DIR}/engine/include/*.[ch]")
list(LENGTH engine_sources source_count)
if(source_count LESS 100)
  message(FATAL_ERROR "The sources of the engine are not found: ${source_count}")
endif()
cp_buffer_marks(problems ${engine_sources})
if(problems)
  message(FATAL_ERROR "Only two calls can have a mark for the buffer check: ${problems}")
endif()
set(mark "// NOLINTNEXTLINE(clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)")
file(READ "${SOURCE_DIR}/engine/src/text.c" permitted)
string(REPLACE "\r" "" permitted "${permitted}")
function(cp_buffer_proof label name from to expected)
  string(REPLACE "${from}" "${to}" changed "${permitted}")
  if(from STREQUAL "")
    set(changed "${to}")
  elseif(changed STREQUAL permitted)
    message(FATAL_ERROR "text.c has no text for the proof ${label}")
  endif()
  set(path "${base}/marks/${name}")
  file(WRITE "${path}" "${changed}")
  cp_buffer_marks(problems "${path}")
  if(NOT "${problems}" MATCHES "${expected}" OR (expected STREQUAL "^$" AND problems))
    message(FATAL_ERROR "The proof ${label} of the buffer marks gives '${problems}'")
  endif()
  message(STATUS "PASS buffer mark proof ${label}")
endfunction()
set(zero "    (void)memset(object, 0, size)")
cp_buffer_proof("other mark" other.c "" "int a; // NOLINT(concurrency-mt-unsafe)\n" "^$")
cp_buffer_proof("third place in text.c" text.c "${mark}\n${zero};\n" "${mark}\n${zero};\n${mark}\n    (void)memset(object, 1, size);\n" "has a mark")
cp_buffer_proof("same call two times" text.c "${mark}\n${zero};\n" "${mark}\n${zero};\n    ${mark}\n${zero};\n" "one permitted call: memset")
cp_buffer_proof("other call" text.c "memcpy(to, from, size)" "memcpy(to, from, size + 1U)" "one permitted call: memcpy")
cp_buffer_proof("call without a mark" text.c "${mark}\n${zero}" "${zero}" "one permitted call: memset")
foreach(line IN ITEMS "${mark}" "// NOLINT" "// NOLINT: reason" "// NOLINTNEXTLINE"
    "// NOLINT(*)" "// NOLINT(cert-*)" "// NOLINTBEGIN(clang-analyzer-*)"
    "// NOLINT(bugprone-macro-parentheses, clang-analyzer-security.insecureAPI.DeprecatedOrUnsafeBufferHandling)")
  cp_buffer_proof("other file: ${line}" other.c "" "void f(void);\n${line}\nint a;\n" "has a mark")
endforeach()
# cp_run sets the environment of a command itself. The command must see the same
# environment, arguments and result as with "cmake -E env", and the environment of
# the case must be as before.
file(WRITE "${base}/case_env_child.cmake" "cmake_policy(SET CMP0054 NEW)
foreach(name IN ITEMS CP_A CP_B CP_C CP_D CP_E)
  if(DEFINED ENV{\${name}})
    message(\"\${name}=<\$ENV{\${name}}>\")
  else()
    message(\"\${name} is not there\")
  endif()
endforeach()
foreach(index RANGE 0 \${CMAKE_ARGC})
  message(\"\${index}=<\${CMAKE_ARGV\${index}}>\")
endforeach()
if(\"\$ENV{CP_E}\" STREQUAL \"fail\")
  message(FATAL_ERROR \"stop\")
endif()
")
file(WRITE "${base}/case_env.cmake" "cmake_policy(SET CMP0054 NEW)
include(\"${SOURCE_DIR}/engine/tests/test_helpers.cmake\")
set(ENV{CP_A} \"old a\")
unset(ENV{CP_B})
set(ENV{CP_C} \"old c\")
unset(ENV{CP_D})
unset(ENV{CP_E})
function(compare kind)
  set(arguments \"\${ARGN}\")
  cp_split_env(changes command arguments)
  if(\"\${command}\" STREQUAL \"\${ARGN}\")
    set(found env)
  else()
    set(found direct)
  endif()
  if(NOT found STREQUAL kind)
    message(FATAL_ERROR \"\${found}, not \${kind}: \${ARGN}\")
  endif()
  execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E environment OUTPUT_VARIABLE before)
  execute_process(COMMAND \${ARGN} WORKING_DIRECTORY \"${base}\"
    RESULT_VARIABLE result1 OUTPUT_VARIABLE out1 ERROR_VARIABLE err1)
  # A case gives a semicolon in an argument as \\; to cp_run.
  set(escaped \"\")
  foreach(argument IN LISTS ARGN)
    string(REPLACE \";\" \"\\\\\\\\;\" argument \"\${argument}\")
    list(APPEND escaped \"\${argument}\")
  endforeach()
  cp_run(\"${base}\" out2 err2 result2 \${escaped})
  execute_process(COMMAND \"\${CMAKE_COMMAND}\" -E environment OUTPUT_VARIABLE after)
  # The order of the variables has no meaning.
  foreach(list IN ITEMS before after)
    string(REPLACE \"\n\" \";\" \${list} \"\${\${list}}\")
    list(SORT \${list})
  endforeach()
  if(NOT \"\${before}\" STREQUAL \"\${after}\")
    message(FATAL_ERROR \"The environment changed: \${before} \${after}\")
  endif()
  if(NOT \"\${result1}|\${out1}|\${err1}\" STREQUAL \"\${result2}|\${out2}|\${err2}\")
    message(FATAL_ERROR \"cmake -E env gives \${result1}|\${out1}|\${err1}
cp_run gives \${result2}|\${out2}|\${err2}\")
  endif()
endfunction()
set(env \"\${CMAKE_COMMAND}\" -E env)
set(empty direct)
if(WIN32)
  set(empty env)
endif()
set(child \"\${CMAKE_COMMAND}\" -P \"${base}/case_env_child.cmake\")
compare(direct \${env} CP_A=1 CP_B=2 \${child})
compare(\${empty} \${env} CP_A= CP_B= --unset=CP_C \"CP_D=a = b\" \${child} X=1 --unset=CP_A)
compare(direct \${env} \"CP_A=/x\\;/y z\" CP_B=1 CP_B=2 CP_E=fail \${child} \"a\\;b\" \"c d\")
compare(direct \${env} --unset=CP_D --unset=CP_A CP_A=3 \${child} \"\")
compare(direct \${env} \${child})
compare(env \"\${CMAKE_COMMAND}\" -E echo CP_A=1)
compare(env \${child} -E env CP_A=1)
")
execute_process(
  COMMAND "${CMAKE_COMMAND}" "-DWORK=${base}/env-work" -P "${base}/case_env.cmake"
  RESULT_VARIABLE env_res
  ERROR_VARIABLE env_err
  TIMEOUT 60)
if(NOT env_res EQUAL 0)
  message(FATAL_ERROR "the environment of a command: ${env_err}")
endif()

file(WRITE "${base}/proofs.json"
  "{\"ok\":true,\"files\":${checked},\"missing_policy\":0,\"late_policy\":0}\n")
message(STATUS "PASS unit_script_policy (${checked} script-mode CMake files): ${base}/proofs.json")
