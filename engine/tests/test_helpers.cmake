if(WIN32)
  set(CP_PATH_SEP ";")
else()
  set(CP_PATH_SEP ":")
endif()

# KiCad programs with one temporary directory share a lock file in it. A program
# that starts while another one makes that file writes a warning on stderr. So
# each test gets its own temporary directory, and tests can run in parallel.
# KiCad for Windows does not use a lock file.
if(NOT WIN32 AND DEFINED WORK AND NOT "${WORK}" STREQUAL "")
  get_filename_component(cp_test_name "${CMAKE_SCRIPT_MODE_FILE}" NAME_WE)
  file(MAKE_DIRECTORY "${WORK}/tmp-${cp_test_name}")
  set(ENV{TMPDIR} "${WORK}/tmp-${cp_test_name}")
endif()

function(cp_fail message)
  message(FATAL_ERROR "${message}")
endfunction()

function(cp_assert_eq actual expected label)
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "${label}: expected '${expected}', got '${actual}'")
  endif()
endfunction()

function(cp_assert_on value label)
  if(NOT "${value}" STREQUAL "ON")
    message(FATAL_ERROR "${label}: expected ON, got '${value}'")
  endif()
endfunction()

function(cp_assert_off value label)
  if(NOT "${value}" STREQUAL "OFF")
    message(FATAL_ERROR "${label}: expected OFF, got '${value}'")
  endif()
endfunction()

function(cp_assert_match value regex label)
  if(NOT "${value}" MATCHES "${regex}")
    message(FATAL_ERROR "${label}: '${value}' does not match ${regex}")
  endif()
endfunction()

function(cp_json_get out_var err_var json)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  set(${out_var} "${value}" PARENT_SCOPE)
  set(${err_var} "${error}" PARENT_SCOPE)
endfunction()

function(cp_json_type out_var err_var json)
  string(JSON value ERROR_VARIABLE error TYPE "${json}" ${ARGN})
  set(${out_var} "${value}" PARENT_SCOPE)
  set(${err_var} "${error}" PARENT_SCOPE)
endfunction()

# A path as a part of a command. The name of the directory for temporary files
# can have a "~" on Windows, and then the command quotes the path.
function(cp_command_path out_var path)
  if("${path}" MATCHES "[^A-Za-z0-9._/:+,@=-]")
    set(path "\"${path}\"")
  endif()
  set(${out_var} "${path}" PARENT_SCOPE)
endfunction()

# The history that KiCad and Git keep in a project. It has more directories than
# a project can have.
function(cp_write_history project text)
  foreach(name IN ITEMS .history .git)
    foreach(number RANGE 1 20)
      file(MAKE_DIRECTORY "${project}/${name}/objects/${number}")
      file(WRITE "${project}/${name}/objects/${number}/x.kicad_sch" "${text}\n")
    endforeach()
  endforeach()
endfunction()

# Write a text file with the line ends of KiCad. On Windows, file(WRITE) makes
# two characters of each line end. The text must end with a line end.
function(cp_write_text path text)
  if(WIN32)
    # A text such as @SOURCE@ must stay.
    set(cp_at "@")
    string(REPLACE "@" "${cp_at}cp_at${cp_at}" text "${text}")
    file(CONFIGURE OUTPUT "${path}" CONTENT "${text}" @ONLY NEWLINE_STYLE UNIX)
  else()
    file(WRITE "${path}" "${text}")
  endif()
endfunction()

# Change a file and give it its bytes again. On Windows, file(WRITE) changes the
# line ends.
function(cp_hold_file path)
  file(COPY_FILE "${path}" "${WORK}/held-file")
endfunction()

function(cp_return_file path)
  file(COPY_FILE "${WORK}/held-file" "${path}")
endfunction()

# Set or remove a variable of the environment. set(ENV{X} "") does nothing if X is
# not there, but "cmake -E env X=" makes an empty X.
function(cp_set_env name value)
  if("${value}" STREQUAL "")
    set(ENV{${name}} "x")
  endif()
  set(ENV{${name}} "${value}")
endfunction()

# Divide "cmake -E env [--unset=NAME | NAME=VALUE]... <program> <argument>..." into
# the changes of the environment and the command. Most commands of the cases have
# this form, and each additional process needs time. A command with another form stays as it is, so CMake does the work.
# unit_script_policy compares the two ways.
# `list` is the name of the variable with the command, because a second call with the
# arguments themselves divides an argument at an escaped semicolon.
function(cp_split_env changes_var command_var list)
  set(changes "")
  set(command "")
  set(index 0)
  set(state env)
  foreach(argument IN LISTS ${list})
    if("${argument}" STREQUAL "")
      continue()
    endif()
    math(EXPR index "${index} + 1")
    string(REPLACE ";" "\\;" item "${argument}")
    if(index LESS_EQUAL 3)
      if((index EQUAL 1 AND NOT "${argument}" STREQUAL "${CMAKE_COMMAND}")
         OR (index EQUAL 2 AND NOT "${argument}" STREQUAL "-E")
         OR (index EQUAL 3 AND NOT "${argument}" STREQUAL "env"))
        set(state other)
        break()
      endif()
    elseif(state STREQUAL "command")
      list(APPEND command "${item}")
    elseif(WIN32 AND "${argument}" MATCHES "^[^=]*=$")
      # A script on Windows cannot make an empty variable.
      set(state other)
      break()
    elseif("${argument}" MATCHES "^--unset=[A-Za-z_][A-Za-z0-9_]*$"
           OR "${argument}" MATCHES "^[A-Za-z_][A-Za-z0-9_]*=")
      list(APPEND changes "${item}")
    elseif(IS_ABSOLUTE "${argument}")
      set(state command)
      list(APPEND command "${item}")
    else()
      set(state other)
      break()
    endif()
  endforeach()
  if(NOT state STREQUAL "command")
    set(changes "")
    set(command "${${list}}")
  endif()
  set(${changes_var} "${changes}" PARENT_SCOPE)
  set(${command_var} "${command}" PARENT_SCOPE)
endfunction()

# A command has 30 seconds. A case sets CP_RUN_TIMEOUT for a command that does
# much more work than the others, so that a busy machine does not stop it.
function(cp_run workdir out_var err_var res_var)
  set(limit 30)
  if(DEFINED CP_RUN_TIMEOUT)
    set(limit "${CP_RUN_TIMEOUT}")
  endif()
  set(arguments "${ARGN}")
  cp_split_env(changes command arguments)
  set(names "")
  foreach(change IN LISTS changes)
    if("${change}" MATCHES "^--unset=(.*)$")
      set(name "${CMAKE_MATCH_1}")
      set(remove TRUE)
    else()
      string(FIND "${change}" "=" position)
      string(SUBSTRING "${change}" 0 ${position} name)
      math(EXPR position "${position} + 1")
      string(SUBSTRING "${change}" ${position} -1 value)
      set(remove FALSE)
    endif()
    list(FIND names "${name}" position)
    if(position EQUAL -1)
      list(APPEND names "${name}")
      set(there_${name} FALSE)
      if(DEFINED ENV{${name}})
        set(there_${name} TRUE)
      endif()
      set(before_${name} "$ENV{${name}}")
    endif()
    if(remove)
      unset(ENV{${name}})
    else()
      cp_set_env("${name}" "${value}")
    endif()
  endforeach()
  execute_process(COMMAND ${command}
    WORKING_DIRECTORY "${workdir}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE output
    ERROR_VARIABLE error
    TIMEOUT "${limit}")
  foreach(name IN LISTS names)
    if(there_${name})
      cp_set_env("${name}" "${before_${name}}")
    else()
      unset(ENV{${name}})
    endif()
  endforeach()
  set(${out_var} "${output}" PARENT_SCOPE)
  set(${err_var} "${error}" PARENT_SCOPE)
  set(${res_var} "${result}" PARENT_SCOPE)
endfunction()

# --- The KiCad of the host -------------------------------------------------
# On POSIX, discovery also reads fixed paths such as /usr/bin/kicad-cli. If
# KiCad is installed, each command of a synthetic case then starts it two times,
# although the case uses a stub. This needs most of the time of the suite and
# makes the result depend on the host.
#
# The default for each case that copperline_add_installed_case registers: the
# commands do not see the KiCad of the host. A new case needs no code for this.
# A case that tests discovery calls cp_show_host_kicad(), so that the installed
# KiCad stays one of the candidates. A case that is registered with add_test and
# without HOST_KICAD_HIDER, such as a real KiCad case, always sees it.
#
# On Windows the ProgramFiles setting of a command has no effect if the
# environment has ProgramW6432, which is usual: Windows gives a new program the
# value of ProgramW6432 as ProgramFiles. So the host stays visible there, and also
# on macOS and in sanitizer and coverage builds: each case must give the same
# result with and without an installed KiCad.
if(NOT DEFINED CP_HOST_PRELOAD)
  set(CP_HOST_PRELOAD "$ENV{LD_PRELOAD}")
endif()

function(cp_hide_host_kicad)
  if("${HOST_KICAD_HIDER}" STREQUAL "")
    return()
  endif()
  if(NOT EXISTS "${HOST_KICAD_HIDER}")
    message(FATAL_ERROR "the test library is missing: ${HOST_KICAD_HIDER}")
  endif()
  # The loader divides the list at spaces and colons and has no escape.
  if("${HOST_KICAD_HIDER}" MATCHES "[ :]")
    message(STATUS "The KiCad of the host stays visible: ${HOST_KICAD_HIDER}")
    return()
  endif()
  if(CP_HOST_PRELOAD STREQUAL "")
    set(ENV{LD_PRELOAD} "${HOST_KICAD_HIDER}")
  else()
    set(ENV{LD_PRELOAD} "${HOST_KICAD_HIDER}:${CP_HOST_PRELOAD}")
  endif()
endfunction()

function(cp_show_host_kicad)
  if(CP_HOST_PRELOAD STREQUAL "")
    unset(ENV{LD_PRELOAD})
  else()
    set(ENV{LD_PRELOAD} "${CP_HOST_PRELOAD}")
  endif()
endfunction()

cp_hide_host_kicad()

function(cp_make_empty directory)
  file(REMOVE_RECURSE "${directory}")
  file(MAKE_DIRECTORY "${directory}")
endfunction()

function(cp_prepare_project destination)
  file(REMOVE_RECURSE "${destination}")
  file(COPY "${FIXTURES}/inspect-mini/" DESTINATION "${destination}")
endfunction()

function(cp_prepare_recorded_project destination)
  cp_prepare_project("${destination}")
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${destination}/copperline-toolchain.json" ONLY_IF_DIFFERENT)
endfunction()

function(cp_prepare_roundtrip_project destination)
  file(REMOVE_RECURSE "${destination}")
  file(COPY "${FIXTURES}/roundtrip-mini/" DESTINATION "${destination}")
endfunction()

function(cp_assert_file_equal left_path right_path label)
  file(SHA256 "${left_path}" left_hash)
  file(SHA256 "${right_path}" right_hash)
  if(NOT left_hash STREQUAL right_hash)
    message(FATAL_ERROR "${label}: files differ: ${left_path} and ${right_path}")
  endif()
endfunction()

function(cp_assert_absent path label)
  if(EXISTS "${path}")
    message(FATAL_ERROR "${label}: unexpected path exists: ${path}")
  endif()
endfunction()

function(cp_assert_no_partial_output destination label)
  cp_assert_absent("${destination}" "${label} destination")
  cp_assert_absent("${destination}.copperline-stage" "${label} staging")
endfunction()

function(cp_assert_published destination label)
  if(NOT EXISTS "${destination}")
    message(FATAL_ERROR "${label}: destination is missing: ${destination}")
  endif()
  cp_assert_absent("${destination}.copperline-stage" "${label} staging")
endfunction()

function(cp_assert_empty_stderr error label)
  if(NOT "${error}" STREQUAL "")
    message(FATAL_ERROR "${label}: stderr not empty: ${error}")
  endif()
endfunction()

function(cp_snapshot directory out_var)
  file(GLOB_RECURSE entries LIST_DIRECTORIES true RELATIVE "${directory}"
    "${directory}/*")
  list(SORT entries)
  set(signature "")
  foreach(entry IN LISTS entries)
    if(IS_DIRECTORY "${directory}/${entry}")
      string(APPEND signature "D:${entry}\n")
    else()
      file(SHA256 "${directory}/${entry}" digest)
      string(APPEND signature "F:${entry}:${digest}\n")
    endif()
  endforeach()
  set(${out_var} "${signature}" PARENT_SCOPE)
endfunction()

function(cp_assert_unchanged before after label)
  if(NOT "${before}" STREQUAL "${after}")
    message(FATAL_ERROR "${label}: input files changed\nBEFORE:\n${before}\nAFTER:\n${after}")
  endif()
endfunction()

function(cp_require_symlink target link label)
  file(CREATE_LINK "${target}" "${link}" RESULT link_result SYMBOLIC)
  if(NOT link_result STREQUAL "0")
    message(FATAL_ERROR "${label}: symbolic link creation failed: ${link_result}")
  endif()
endfunction()

function(cp_install_stub destination version commit)
  file(REMOVE_RECURSE "${destination}")
  file(MAKE_DIRECTORY "${destination}/bin")
  file(MAKE_DIRECTORY "${destination}/share/kicad")
  configure_file("${STUB_EXE}" "${destination}/bin/kicad-cli${EXE_SUFFIX}" COPYONLY)
  if(UNIX)
    file(CHMOD "${destination}/bin/kicad-cli${EXE_SUFFIX}" PERMISSIONS
      OWNER_READ OWNER_WRITE OWNER_EXECUTE
      GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
  endif()
  file(COPY "${FIXTURES}/synthetic-kicad/share/kicad/"
    DESTINATION "${destination}/share/kicad")
  file(WRITE "${destination}/bin/stub-version.txt" "${version}\n")
  file(WRITE "${destination}/bin/stub-commit.txt" "${commit}\n")
endfunction()

function(cp_stub_cli out_var directory)
  set(${out_var} "${directory}/bin/kicad-cli${EXE_SUFFIX}" PARENT_SCOPE)
endfunction()

function(cp_stub_share out_var directory)
  set(${out_var} "${directory}/share/kicad" PARENT_SCOPE)
endfunction()

function(cp_expect_error result json code category reason label)
  cp_assert_eq("${result}" "${code}" "${label}: exit code")
  cp_json_get(ok okerr "${json}" "ok")
  cp_assert_eq("${ok}" "OFF" "${label}: ok")
  cp_json_get(got_category cat_err "${json}" "error" "category")
  cp_assert_eq("${got_category}" "${category}" "${label}: category")
  cp_json_get(got_reason reason_err "${json}" "error" "reason")
  cp_assert_eq("${got_reason}" "${reason}" "${label}: reason")
  cp_json_get(recovery recovery_err "${json}" "error" "recovery")
  if(NOT (recovery_err STREQUAL "" OR recovery_err STREQUAL "NOTFOUND"))
    message(FATAL_ERROR "${label}: error.recovery lookup failed: ${recovery_err}")
  endif()
  cp_json_type(recovery_type recovery_type_err "${json}" "error" "recovery")
  if(NOT (recovery_type_err STREQUAL "" OR recovery_type_err STREQUAL "NOTFOUND")
     OR NOT recovery_type STREQUAL "STRING"
     OR "${recovery}" STREQUAL "")
    message(FATAL_ERROR "${label}: recovery must be a nonempty JSON string")
  endif()
  # Each refusal about a board says what it measured (#60).
  cp_json_get(schema schema_err "${json}" "schema")
  if("${schema}" MATCHES "^copperline\\.board-")
    foreach(member IN ITEMS check object measured limit message)
      cp_json_get(value value_err "${json}" "error" "${member}")
      if("${value}" STREQUAL "" OR "${value}" MATCHES "-NOTFOUND$")
        message(FATAL_ERROR "${label}: error.${member} has no value in ${json}")
      endif()
    endforeach()
  endif()
endfunction()

function(cp_run_stub stub_dir empty_dir workdir out_var err_var res_var)
  cp_stub_cli(stub_cli "${stub_dir}")
  cp_stub_share(stub_share "${stub_dir}")
  cp_run("${workdir}" out err result
    "${CMAKE_COMMAND}" -E env
    "PATH=${empty_dir}"
    "ProgramFiles=${empty_dir}"
    "KICAD_CLI=${stub_cli}"
    "KICAD_SHARE=${stub_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" ${ARGN})
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${result}" PARENT_SCOPE)
endfunction()

function(cp_run_no_cli empty_dir workdir out_var err_var res_var)
  cp_run("${workdir}" out err result
    "${CMAKE_COMMAND}" -E env
    "PATH=${empty_dir}"
    "ProgramFiles=${empty_dir}"
    "KICAD_CLI="
    "KICAD_SHARE="
    "COPPERLINE_KICAD_TIMEOUT_MS="
    "${CLI}" ${ARGN})
  set(${out_var} "${out}" PARENT_SCOPE)
  set(${err_var} "${err}" PARENT_SCOPE)
  set(${res_var} "${result}" PARENT_SCOPE)
endfunction()

function(cp_json_assert_eq json expected label)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(NOT error STREQUAL "" AND NOT error STREQUAL "NOTFOUND")
    message(FATAL_ERROR "${label}: JSON path error: ${error}")
  endif()
  if(NOT "${value}" STREQUAL "${expected}")
    message(FATAL_ERROR "${label}: expected '${expected}', got '${value}'")
  endif()
endfunction()

function(cp_json_assert_on json label)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if((NOT error STREQUAL "" AND NOT error STREQUAL "NOTFOUND") OR NOT "${value}" STREQUAL "ON")
    message(FATAL_ERROR "${label}: expected JSON true, error='${error}' value='${value}'")
  endif()
endfunction()

function(cp_json_assert_off json label)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if((NOT error STREQUAL "" AND NOT error STREQUAL "NOTFOUND") OR NOT "${value}" STREQUAL "OFF")
    message(FATAL_ERROR "${label}: expected JSON false, error='${error}' value='${value}'")
  endif()
endfunction()

function(cp_json_assert_type json expected label)
  string(JSON value ERROR_VARIABLE error TYPE "${json}" ${ARGN})
  if((NOT error STREQUAL "" AND NOT error STREQUAL "NOTFOUND") OR NOT "${value}" STREQUAL "${expected}")
    message(FATAL_ERROR "${label}: expected JSON type ${expected}, error='${error}' value='${value}'")
  endif()
endfunction()

function(cp_json_assert_match json regex label)
  string(JSON value ERROR_VARIABLE error GET "${json}" ${ARGN})
  if(NOT error STREQUAL "" AND NOT error STREQUAL "NOTFOUND")
    message(FATAL_ERROR "${label}: JSON path error: ${error}")
  endif()
  if(NOT "${value}" MATCHES "${regex}")
    message(FATAL_ERROR "${label}: '${value}' does not match ${regex}")
  endif()
endfunction()

function(cp_json_length json out_var)
  string(JSON value ERROR_VARIABLE error LENGTH "${json}" ${ARGN})
  if(NOT error STREQUAL "" AND NOT error STREQUAL "NOTFOUND")
    message(FATAL_ERROR "JSON length error for ${ARGN}: ${error}")
  endif()
  set(${out_var} "${value}" PARENT_SCOPE)
endfunction()

function(cp_json_find_cli out_var json substring)
  string(JSON len ERROR_VARIABLE error LENGTH "${json}" "toolchain" "available")
  set(index "-1")
  if((error STREQUAL "" OR error STREQUAL "NOTFOUND") AND len GREATER 0)
    math(EXPR last "${len}-1")
    foreach(i RANGE 0 ${last})
      string(JSON cli GET "${json}" "toolchain" "available" ${i} "cli")
      if(cli MATCHES "${substring}")
        set(index "${i}")
      endif()
    endforeach()
  endif()
  set(${out_var} "${index}" PARENT_SCOPE)
endfunction()

# Change the width in the original text of one board object. The object ends
# with its UUID, so all changed bytes are before the UUID.
function(cp_board_with_width input object uuid old new out_var)
  file(READ "${input}" content)
  string(FIND "${content}" "${uuid}" uuid_at)
  string(SUBSTRING "${content}" 0 ${uuid_at} head)
  string(FIND "${head}" "\t(${object}" start REVERSE)
  string(SUBSTRING "${content}" ${uuid_at} -1 tail)
  string(SUBSTRING "${head}" ${start} -1 block)
  string(SUBSTRING "${head}" 0 ${start} head)
  string(REPLACE "(width ${old})" "(width ${new})" changed "${block}")
  if("${changed}" STREQUAL "${block}")
    message(FATAL_ERROR "The ${object} ${uuid} does not have the width ${old}")
  endif()
  set(${out_var} "${head}${changed}${tail}" PARENT_SCOPE)
endfunction()

# Write text with CRLF line ends. CMake can add the CR itself on Windows.
function(cp_write_crlf path text)
  file(WRITE "${path}" "${text}")
  file(READ "${path}" hex HEX)
  if(NOT hex MATCHES "0d0a")
    string(REPLACE "\n" "\r\n" text "${text}")
    file(WRITE "${path}" "${text}")
  endif()
endfunction()

# Find the newest board format in a data directory: its number, its KiCad
# version, and the KiCad version of the newest format that has a writer.
function(cp_newest_board_format directory out_number out_kicad out_upgrade)
  file(GLOB format_files "${directory}/kicad-*-board.json")
  set(newest 0)
  set(newest_writer 0)
  foreach(format_file IN LISTS format_files)
    file(READ "${format_file}" json)
    string(JSON number GET "${json}" "format")
    string(JSON kicad GET "${json}" "kicad")
    string(JSON writers LENGTH "${json}" "writers")
    if(number GREATER newest)
      set(newest "${number}")
      set(${out_kicad} "${kicad}" PARENT_SCOPE)
    endif()
    if(writers GREATER 0 AND number GREATER newest_writer)
      set(newest_writer "${number}")
      set(${out_upgrade} "${kicad}" PARENT_SCOPE)
    endif()
  endforeach()
  set(${out_number} "${newest}" PARENT_SCOPE)
endfunction()
