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
# seconds, and the sweep over all stock libraries has a longer one.
file(WRITE "${base}/case_limit.cmake" "cmake_policy(SET CMP0054 NEW)
include(\"${SOURCE_DIR}/engine/tests/test_helpers.cmake\")
foreach(limit IN ITEMS 1 20)
  set(CP_RUN_TIMEOUT \"\${limit}\")
  cp_run(\"${base}\" out err short_\${limit} \"\${CMAKE_COMMAND}\" -E sleep 3)
  unset(CP_RUN_TIMEOUT)
endforeach()
cp_run(\"${base}\" out err usual \"\${CMAKE_COMMAND}\" -E sleep 3)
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

file(WRITE "${base}/proofs.json"
  "{\"ok\":true,\"files\":${checked},\"missing_policy\":0,\"late_policy\":0}\n")
message(STATUS "PASS unit_script_policy (${checked} script-mode CMake files): ${base}/proofs.json")
