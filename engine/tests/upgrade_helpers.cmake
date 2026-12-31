# Two stubs, a project that the old one recorded, and the steps of an upgrade
# between them. The case sets base. It can also set cli, old_version, old_commit,
# new_version and new_commit. Without them, cli is UPGRADE_CLI, which has a profile
# of invented builds.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/check_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/review_helpers.cmake" NO_POLICY_SCOPE)
set(commit "abcdef0123456789abcdef0123456789abcdef01")
set(other_commit "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb")
set(amp "${base}/work/amp")
set(preview "${amp}.copperline-upgrade")
if(NOT DEFINED cli)
  set(cli "${UPGRADE_CLI}")
  set(old_version 10.0.4)
  set(new_version 10.0.30)
  set(old_commit "${commit}")
  set(new_commit "${commit}")
endif()
set(copy "${amp}-kicad-${new_version}")
set(tools "new;old")
# KICAD_CLI selects one of two installations with the same version.
set(selected "")
set(stop "")
# The name of the directory of the programs, and KICAD_SHARE.
set(folder bin)
set(share "")

# A KiCad with answers for its own version.
function(install name version build)
  cp_install_stub("${base}/${name}" "${version}" "${build}")
  file(COPY "${source}/answers" DESTINATION "${base}/${name}/bin")
  cp_schem_edit("${base}/${name}/bin/answers/netlist.xml" "Eeschema 10.0.9"
    "Eeschema ${version}")
  cp_schem_edit("${base}/${name}/bin/answers/rules.json"
    "\"kicad_version\": \"10.0.9\"" "\"kicad_version\": \"${version}\"")
  # The report of KiCad for the board of the fixture "board-proof".
  file(COPY_FILE "${FIXTURES}/board-proof/answers/report.json"
    "${base}/${name}/bin/answers/board.json")
  cp_schem_edit("${base}/${name}/bin/answers/board.json"
    "\"kicad_version\": \"10.0.9\"" "\"kicad_version\": \"${version}\"")
  cp_schem_edit("${base}/${name}/bin/answers/board.json"
    "\"source\": \"proof." "\"source\": \"dual-follower.")
  file(TOUCH "${base}/${name}/bin/stub-answers" "${base}/${name}/bin/stub-upgrade")
endfunction()

# Both stubs and a project with the record of the old one.
function(fresh_all)
  file(REMOVE_RECURSE "${base}/work")
  file(MAKE_DIRECTORY "${base}/work")
  file(COPY "${source}/project/" DESTINATION "${amp}")
  file(COPY_FILE "${FIXTURES}/toolchain-recorded.json"
    "${amp}/copperline-toolchain.json")
  cp_schem_edit("${amp}/copperline-toolchain.json" "10.0.8" "${old_version}")
  cp_schem_edit("${amp}/copperline-toolchain.json"
    "e432beac2668303194ba2040274f9e5efe773fc0" "${old_commit}")
  install(old "${old_version}" "${old_commit}")
  install(new "${new_version}" "${new_commit}")
endfunction()

# The installations are those in tools. Each result goes to the output. The status
# "any" is for a command that the case then does again with its status.
function(run label status)
  set(paths "${base}/empty")
  foreach(name IN LISTS tools)
    string(APPEND paths "${CP_PATH_SEP}${base}/${name}/${folder}")
  endforeach()
  string(REPLACE ";" "\\;" path_env "PATH=${paths}")
  cp_run("${base}/work" out err result "${CMAKE_COMMAND}" -E env
    "${path_env}" "ProgramFiles=${base}/empty" "TMPDIR=${base}/tmp"
    "TMP=${base}/tmp" "TEMP=${base}/tmp" "KICAD_CLI=${selected}"
    "KICAD_SHARE=${share}"
    "COPPERLINE_KICAD_TIMEOUT_MS=" "COPPERLINE_TEST_UPGRADE_STOP=${stop}"
    "${cli}" upgrade ${ARGN})
  if(NOT "${status}" STREQUAL "any")
    cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  endif()
  cp_assert_empty_stderr("${err}" "${label}")
  file(GLOB left "${base}/tmp/copperline*")
  if("${stop}" STREQUAL "")
    cp_assert_eq("${left}" "" "${label}: temporary files")
    cp_json_assert_eq("${out}" "copperline.upgrade.v1" "${label}" schema)
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The report lists both stubs. A KiCad of the host can also be in the list.
function(lists_builds label)
  cp_json_length("${out}" count installed)
  set(versions "")
  foreach(index RANGE 1 ${count})
    math(EXPR index "${index}-1")
    string(JSON version GET "${out}" installed ${index} version)
    list(APPEND versions "${version}")
  endforeach()
  foreach(version IN ITEMS "${old_version}" "${new_version}")
    list(FIND versions "${version}" at)
    if(at EQUAL -1)
      cp_fail("${label}: ${version} is not in the list of installed builds: ${versions}")
    endif()
  endforeach()
endfunction()

# The project of the user has the same bytes after each command.
function(command label status state)
  cp_snapshot("${amp}" before)
  run("${label}" "${status}" ${ARGN})
  cp_snapshot("${amp}" after)
  cp_assert_unchanged("${before}" "${after}" "${label}")
  if(NOT "${state}" STREQUAL "")
    cp_json_assert_eq("${out}" "${state}" "${label}: state" state)
  endif()
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(make_preview label)
  command("${label}" 0 ready_for_confirmation amp)
  string(JSON digest GET "${out}" digest)
  set(out "${out}" PARENT_SCOPE)
  set(digest "${digest}" PARENT_SCOPE)
endfunction()

# A refused command makes no copy.
function(refuse_upgrade label status reason)
  command("${label}" "${status}" "" amp ${ARGN})
  cp_json_assert_eq("${out}" "${reason}" "${label}: reason" error reason)
  cp_json_assert_off("${out}" "${label}: ok" ok)
  cp_assert_absent("${copy}" "${label}")
  cp_assert_absent("${copy}.copperline-adopt" "${label}")
  set(out "${out}" PARENT_SCOPE)
endfunction()
