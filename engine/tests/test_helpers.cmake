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

# --- A search for KiCad that is not complete -------------------------------
# Give some values of PATH with the programs of one installation. The search
# reaches a limit in each of them. UNREAD_NAMES has their names, and
# UNREAD_<name> has the text. A name says which limit it is and where the
# installation is.
function(cp_unread_searches directory program_directory)
  set(root "/")
  if(WIN32)
    set(root "C:/")
  endif()
  set(names "")
  # The position that the search does not reach is the first one.
  foreach(place 1025 512 1)
    set(path "")
    foreach(i RANGE 1 1025)
      if(i EQUAL place)
        string(APPEND path "${program_directory}${CP_PATH_SEP}")
      else()
        string(APPEND path "${root}cp-none-${i}${CP_PATH_SEP}")
      endif()
    endforeach()
    list(APPEND names "entry_${place}")
    set(UNREAD_entry_${place} "${path}" PARENT_SCOPE)
  endforeach()
  # Windows has no variable of this length.
  if(NOT WIN32)
    string(REPEAT "p" 499 unit)
    string(REPEAT "${unit}${CP_PATH_SEP}" 70 path)
    list(APPEND names bytes_last bytes_first)
    set(UNREAD_bytes_first "${program_directory}${CP_PATH_SEP}${path}" PARENT_SCOPE)
    set(UNREAD_bytes_last "${path}${program_directory}" PARENT_SCOPE)
  endif()
  set(path "")
  foreach(i RANGE 1 8)
    cp_install_stub("${directory}/more-${i}" "11.0.0"
      "0123456789abcdef0123456789abcdef01234567")
    string(APPEND path "${directory}/more-${i}/bin${CP_PATH_SEP}")
  endforeach()
  list(APPEND names installation_last installation_first)
  set(UNREAD_installation_first "${program_directory}${CP_PATH_SEP}${path}" PARENT_SCOPE)
  set(UNREAD_installation_last "${path}${program_directory}" PARENT_SCOPE)
  set(UNREAD_NAMES "${names}" PARENT_SCOPE)
endfunction()

# Run a command with this PATH and KICAD_CLI. The caller sets workdir and
# temporary, the directories for the work and for temporary files. It can set
# search_share, the value of KICAD_SHARE. Without ProgramW6432, Windows keeps the
# value of ProgramFiles, so the search does not find the KiCad of the host, as on
# Linux. The real one needs approximately one second for its version.
function(cp_run_search path cli)
  string(REPLACE ";" "\\;" path_env "PATH=${path}")
  cp_run("${workdir}" out err result "${CMAKE_COMMAND}" -E env
    --unset=ProgramW6432 "${path_env}" "ProgramFiles=${workdir}"
    "TMPDIR=${temporary}" "TMP=${temporary}" "TEMP=${temporary}" "KICAD_CLI=${cli}" "KICAD_SHARE=${search_share}"
    "COPPERLINE_KICAD_TIMEOUT_MS=" "${CLI}" ${ARGN})
  set(out "${out}" PARENT_SCOPE)
  set(err "${err}" PARENT_SCOPE)
  set(result "${result}" PARENT_SCOPE)
endfunction()

# The command can write into libraries that the search did not find, so it must
# write nothing. KICAD_CLI does not help, and the recovery text says it.
function(cp_refuse_search label path cli)
  cp_run_search("${path}" "${cli}" ${ARGN})
  cp_assert_eq("${result}" "2" "${label}: exit (${err}) ${out}")
  cp_json_assert_eq("${out}" "limit_exceeded" "${label}: reason" "error"
    "reason")
  cp_json_assert_match("${out}" "^Keep PATH within 1024 .* also with KICAD_CLI"
    "${label}: recovery" "error" "recovery")
  set(out "${out}" PARENT_SCOPE)
endfunction()

# KiCad 7, 8 and 9 beside the KiCad that a command uses. Their official tables
# have no version, and the footprint tables have names and paths without quotes.
# OLD_PATH is a PATH with all three, and OLD_SHARES has their libraries.
function(cp_old_kicads directory)
  set(path "")
  set(shares "")
  foreach(version 7 8 9)
    set(old "${directory}/old-kicad-${version}")
    cp_install_stub("${old}" "${version}.0.1"
      "0123456789abcdef0123456789abcdef01234567")
    file(WRITE "${old}/share/kicad/template/sym-lib-table" "(sym_lib_table
  (lib (name \"Device\")(type \"KiCad\")(uri \"\${KICAD${version}_SYMBOL_DIR}/Device.kicad_sym\")(options \"\")(descr \"Some devices\"))
)
")
    file(WRITE "${old}/share/kicad/template/fp-lib-table" "(fp_lib_table
  (lib (name Resistor_SMD)(type KiCad)(uri \${KICAD${version}_FOOTPRINT_DIR}/Resistor_SMD.pretty)(options \"\")(descr \"Some resistors\"))
)
")
    string(APPEND path "${old}/bin${CP_PATH_SEP}")
    list(APPEND shares "${old}/share/kicad")
  endforeach()
  set(OLD_PATH "${path}" PARENT_SCOPE)
  set(OLD_SHARES "${shares}" PARENT_SCOPE)
endfunction()

# A command that makes a private copy works beside them, and it refuses their
# libraries as the place of the copy. The other arguments are the command, with
# OUTPUT for a new file or directory. The caller sets base. It can set
# beside_stub, the installation that KICAD_CLI selects.
function(cp_beside_old label status)
  if(NOT DEFINED beside_stub)
    set(beside_stub "${base}/stub")
  endif()
  cp_old_kicads("${base}")
  cp_stub_cli(cli "${beside_stub}")
  set(workdir "${base}/cwd")
  string(REPLACE "OUTPUT" "${base}/beside-old" command "${ARGN}")
  foreach(search_share "" "${beside_stub}/share/kicad")
    set(temporary "${base}/tmp")
    file(MAKE_DIRECTORY "${temporary}")
    cp_run_search("${OLD_PATH}" "${cli}" ${command})
    cp_assert_eq("${result}" "${status}"
      "${label} beside old versions, KICAD_SHARE '${search_share}' (${err}) ${out}")
    file(REMOVE_RECURSE "${base}/beside-old")
    foreach(temporary IN LISTS OLD_SHARES)
      cp_run_search("${OLD_PATH}" "${cli}" ${command})
      cp_json_assert_eq("${out}" "invalid_destination"
        "${label}: a copy in ${temporary}" error reason)
      cp_json_assert_match("${out}" "^Set TMPDIR, TMP and TEMP "
        "${label}: recovery" error recovery)
      file(GLOB left "${temporary}/copperline*")
      cp_assert_eq("${left}" "" "${label}: a copy in ${temporary}")
      cp_assert_absent("${base}/beside-old" "${label}")
    endforeach()
  endforeach()
endfunction()

# ngspice works in a directory beside the output, which must not be in the
# libraries of an installed KiCad. OLD_PATH and OLD_SHARES come from cp_old_kicads. The arguments are the
# command without --output.
function(cp_simulate_in_libraries)
  cp_old_kicads("${base}")
  cp_stub_cli(cli "${base}/stub")
  set(workdir "${base}/cwd")
  set(temporary "${base}/tmp")
  set(search_share "")
  foreach(share IN LISTS OLD_SHARES)
    cp_snapshot("${share}" before)
    cp_run_search("${OLD_PATH}" "${cli}" ${ARGN} --output "${share}/new")
    cp_json_assert_eq("${out}" "invalid_destination" "output in ${share}"
      error reason)
    cp_snapshot("${share}" after)
    cp_assert_unchanged("${before}" "${after}" "output in ${share}")
  endforeach()
endfunction()

# KICAD_SHARE names the libraries that the command reads. It must not remove the
# protection of the libraries of an installation. first is the installation that
# KICAD_CLI selects. The other arguments are the command, with OUTPUT for the
# new directory. reason is the one for a directory that is protected.
function(cp_protect_installations directory first reason)
  set(other "${directory}/share-other")
  set(third "${directory}/share-third")
  foreach(copy "${other}" "${third}")
    file(REMOVE_RECURSE "${copy}")
    file(COPY "${first}/" DESTINATION "${copy}")
  endforeach()
  file(REMOVE_RECURSE "${third}/bin")
  cp_stub_cli(cli "${first}")
  cp_snapshot("${first}/share" first_before)
  cp_snapshot("${other}" other_before)
  cp_snapshot("${third}" third_before)
  foreach(set "" "${first}" "${other}" "${third}")
    set(search_share "")
    set(outputs "${first}/share/kicad/new" "${other}/share/kicad/new")
    if(NOT set STREQUAL "")
      set(search_share "${set}/share/kicad")
    endif()
    if(set STREQUAL "${third}")
      list(APPEND outputs "${third}/share/kicad/new"
        "${other}/share/kicad/symbols/new")
    endif()
    foreach(output IN LISTS outputs)
      set(label "KICAD_SHARE '${search_share}', output ${output}")
      string(REPLACE "OUTPUT" "${output}" command "${ARGN}")
      cp_run_search("${other}/bin" "${cli}" ${command})
      cp_expect_error("${result}" "${out}" "2" "invalid_input" "${reason}"
        "${label}")
      cp_assert_absent("${output}" "${label}")
      cp_assert_absent("${output}.copperline-stage" "${label}")
    endforeach()
  endforeach()
  # A setting without libraries stops the command before the check.
  foreach(set "${directory}/no-share" "${cli}")
    set(search_share "${set}")
    string(REPLACE "OUTPUT" "${other}/share/kicad/new" command "${ARGN}")
    cp_run_search("${other}/bin" "${cli}" ${command})
    if(result STREQUAL "0")
      message(FATAL_ERROR "invalid KICAD_SHARE ${set}: ${out}")
    endif()
    cp_assert_absent("${other}/share/kicad/new" "invalid KICAD_SHARE ${set}")
  endforeach()
  # Another directory is permitted. An installation without a share directory
  # has no libraries, so it does not stop the command.
  set(search_share "${first}/share/kicad")
  string(REPLACE "OUTPUT" "${directory}/share-free-1" command "${ARGN}")
  cp_run_search("${other}/bin" "${cli}" ${command})
  cp_assert_eq("${result}" "0" "free directory: exit (${out})")
  cp_snapshot("${first}/share" first_after)
  cp_snapshot("${other}" other_after)
  cp_snapshot("${third}" third_after)
  cp_assert_unchanged("${first_before}" "${first_after}" "first installation")
  cp_assert_unchanged("${other_before}" "${other_after}" "other installation")
  cp_assert_unchanged("${third_before}" "${third_after}" "third directory")
  # The name of the directory of the program does not matter.
  cp_stub_cli(tool "${other}")
  string(REPLACE "/bin/" "/tools/" tool "${tool}")
  file(RENAME "${other}/bin" "${other}/tools")
  string(REPLACE "OUTPUT" "${other}/share/kicad/new" command "${ARGN}")
  cp_run_search("${other}/tools" "${cli}" ${command})
  cp_expect_error("${result}" "${out}" "2" "invalid_input" "${reason}"
    "program outside bin")
  cp_assert_absent("${other}/share/kicad/new" "program outside bin")
  file(REMOVE_RECURSE "${other}/share")
  string(REPLACE "OUTPUT" "${directory}/share-free-2" command "${ARGN}")
  cp_run_search("${other}/tools" "${cli}" ${command})
  cp_assert_eq("${result}" "0" "no share directory: exit (${out})")
  string(REPLACE "OUTPUT" "${directory}/share-free-3" command "${ARGN}")
  cp_run_search("${other}/tools" "${tool}" ${command})
  cp_assert_eq("${result}" "0" "libraries of KICAD_SHARE: exit (${out})")
  # An older KiCad beside it stops nothing, and its libraries are protected.
  cp_old_kicads("${directory}")
  set(free "${directory}/share-old")
  foreach(search_share "" "${first}/share/kicad")
    string(APPEND free "-1")
    foreach(output "${free}" ${OLD_SHARES})
      string(REPLACE "OUTPUT" "${output}/new" command "${ARGN}")
      set(label "older versions, KICAD_SHARE '${search_share}', ${output}")
      if(output STREQUAL free)
        file(MAKE_DIRECTORY "${free}")
        cp_run_search("${OLD_PATH}" "${cli}" ${command})
        cp_assert_eq("${result}" "0" "${label}: exit (${out})")
        continue()
      endif()
      cp_run_search("${OLD_PATH}" "${cli}" ${command})
      cp_expect_error("${result}" "${out}" "2" "invalid_input" "${reason}"
        "${label}")
      cp_assert_absent("${output}/new" "${label}")
    endforeach()
  endforeach()
endfunction()

# KiCad keeps the projects and the libraries of a user in ~/.local/share/kicad/10.0
# on Linux. This is beside ~/.local/bin, the usual place for a link to KiCad or a
# script. first is the real installation. The other arguments are the command,
# with PROJECT for a copy of source in this directory and OUTPUT for the new
# directory beside it. reason is the one for a directory that is protected.
function(cp_in_user_directory directory first source reason)
  set(home "${directory}/home/.local")
  set(user "${home}/share/kicad/10.0")
  cp_stub_cli(real "${first}")
  cp_stub_cli(own "${home}")
  set(kinds script)
  if(NOT WIN32)
    list(APPEND kinds link)
  endif()
  string(REPLACE "PROJECT" "${user}/projects/amp" command "${ARGN}")
  foreach(kind IN LISTS kinds)
    file(REMOVE_RECURSE "${home}")
    foreach(name projects symbols footprints template 3dmodels)
      file(MAKE_DIRECTORY "${user}/${name}")
    endforeach()
    file(COPY "${source}/" DESTINATION "${user}/projects/amp")
    file(COPY "${first}/bin/" DESTINATION "${home}/bin")
    if(kind STREQUAL link)
      file(REMOVE "${own}")
      file(CREATE_LINK "${real}" "${own}" SYMBOLIC)
    endif()
    # A host can have a KiCad too. Then only a project with a record works
    # without KICAD_CLI.
    set(clis "${real}" "${own}")
    if(EXISTS "${source}/copperline-toolchain.json")
      list(APPEND clis none)
    endif()
    foreach(cli IN LISTS clis)
      foreach(search_share "" "${first}/share/kicad")
        # A script has no libraries of its own.
        if(kind STREQUAL script AND search_share STREQUAL ""
            AND NOT cli STREQUAL real)
          continue()
        endif()
        set(label "${kind}, KICAD_CLI ${cli}, KICAD_SHARE '${search_share}'")
        string(REPLACE "OUTPUT" "${user}/projects/new" run "${command}")
        string(REPLACE "none" "" setting "${cli}")
        cp_run_search("${home}/bin" "${setting}" ${run})
        cp_assert_eq("${result}" "0" "${label}: exit (${out})")
        file(REMOVE_RECURSE "${user}/projects/new")
      endforeach()
    endforeach()
    # A real installation in the same directory stays protected. The search keeps
    # one path of a program, so the setting names the link.
    if(kind STREQUAL link)
      set(real "${own}")
    endif()
    file(COPY "${first}/share/kicad/" DESTINATION "${home}/share/kicad")
    foreach(search_share "" "${first}/share/kicad")
      foreach(output "${home}/share/kicad/new" "${user}/projects/new")
        string(REPLACE "OUTPUT" "${output}" run "${command}")
        cp_run_search("${home}/bin" "${real}" ${run})
        cp_expect_error("${result}" "${out}" "2" "invalid_input" "${reason}"
          "${kind}, installation in ${home}, ${output}")
        cp_assert_absent("${output}" "${kind}, installation in ${home}")
      endforeach()
    endforeach()
  endforeach()
endfunction()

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
