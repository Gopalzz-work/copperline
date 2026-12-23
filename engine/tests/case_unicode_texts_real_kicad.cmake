# KiCad and Copperline read the same texts: before and after an edit, and after
# KiCad saved the project again.
cmake_policy(SET CMP0011 NEW)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/test_helpers.cmake")
include("${SCRIPTS}/unicode_helpers.cmake")
foreach(name REAL_KICAD_CLI REAL_KICAD_SHARE)
  if("${${name}}" STREQUAL "")
    message(FATAL_ERROR "${name} is required")
  endif()
endforeach()
# kicad-cli reads a file name outside ASCII only with a UTF-8 locale.
if(NOT WIN32)
  set(ENV{LC_ALL} "C.UTF-8")
endif()
set(base "${WORK}/unicode-texts-real")
cp_make_empty("${base}")
cp_private_temp("${base}")
cp_make_empty("${base}/empty")
cp_make_empty("${base}/cwd")

function(cp_text_run label out_var)
  cp_run("${base}/cwd" out err res "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
    "COPPERLINE_KICAD_TIMEOUT_MS=" "${CLI}" ${ARGN})
  cp_assert_eq("${res}" "0" "${label} exit (${out}${err})")
  set(${out_var} "${out}" PARENT_SCOPE)
endfunction()

function(cp_netlist project out_var)
  cp_run("${base}/cwd" out err res "${REAL_KICAD_CLI}" sch export netlist
    --format kicadsexpr -o "${base}/current.net"
    "${project}/connectivity-mini.kicad_sch")
  cp_assert_eq("${res}" "0" "netlist (${out}${err})")
  file(READ "${base}/current.net" text)
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

function(cp_need text part label)
  string(FIND "${text}" "${part}" at)
  if(at EQUAL -1)
    message(FATAL_ERROR "${label}: KiCad does not report ${part}")
  endif()
endfunction()

# Compare each part, net and sheet name of the netlist with inspect.
function(cp_compare project label)
  cp_netlist("${project}" netlist)
  foreach(i RANGE 0 5)
    list(GET TEXT_REFERENCES ${i} reference)
    cp_need("${netlist}"
      "(ref \"${reference}\")\n\t\t\t(value \"${TEXT_FILE_${i}}\")" "${label} part ${i}")
    if(NOT WIN32 OR i LESS 5)
      cp_text_run("${label} part ${i}" out inspect "${project}" --part "${reference}")
      cp_text_check_report("${out}" ${i} "${reference}" "${label} part ${i}")
    endif()
  endforeach()
  foreach(i RANGE 0 1)
    cp_need("${netlist}" "(name \"/${TEXT_NET_FILE_${i}}\")" "${label} net ${i}")
    if(NOT WIN32)
      cp_text_run("${label} net ${i}" out inspect "${project}" --net "${TEXT_NET_${i}}")
      cp_json_assert_on("${out}" "${label} net ${i}" "selection" "found")
    endif()
  endforeach()
  cp_need("${netlist}" "(name \"/${TEXT_SHEET_NAME_FILE}/\")" "${label} sheet name")
  cp_text_run("${label} inventory" out inspect "${project}")
  cp_need("${out}" "\"name\":\"${TEXT_SHEET_NAME_FILE}\"" "${label} inspect sheet name")
endfunction()

function(cp_resave project)
  foreach(sheet IN ITEMS connectivity-mini.kicad_sch "${TEXT_SHEET_FILE}"
      nested/tap.kicad_sch)
    cp_run("${base}/cwd" out err res "${REAL_KICAD_CLI}" sch upgrade --force
      "${project}/${sheet}")
    cp_assert_eq("${res}" "0" "re-save ${sheet} (${out}${err})")
  endforeach()
endfunction()

cp_text_project("${base}/project")
cp_compare("${base}/project" "source")
file(COPY "${base}/project/" DESTINATION "${base}/saved")
cp_resave("${base}/saved")
cp_compare("${base}/saved" "re-saved source")

foreach(i RANGE 0 5)
  if(WIN32 AND NOT TEXT_VALUE_${i} MATCHES "^[ -~]*$")
    continue()
  endif()
  set(copy "${base}/edit-${i}")
  cp_text_run("edit ${i}" out roundtrip "${base}/project" --copy "${copy}"
    --edit-sheet connectivity-mini.kicad_sch --edit-ref TP7
    --edit-value "${TEXT_VALUE_${i}}")
  foreach(state IN ITEMS edited re-saved)
    if(state STREQUAL "re-saved")
      cp_resave("${copy}")
    endif()
    cp_netlist("${copy}" netlist)
    cp_need("${netlist}" "(ref \"TP7\")\n\t\t\t(value \"${TEXT_FILE_${i}}\")"
      "edit ${i} ${state}")
    # KiCad writes the same characters as Copperline for this value.
    cp_text_check_value("${copy}/connectivity-mini.kicad_sch" "${TEXT_FILE_${i}}"
      "edit ${i} ${state}")
    cp_text_run("edit ${i} ${state}" out inspect "${copy}" --part TP7)
    cp_text_check_report("${out}" ${i} TP7 "edit ${i} ${state}")
  endforeach()
endforeach()
message(STATUS "PASS installed_unicode_texts_real_kicad")
