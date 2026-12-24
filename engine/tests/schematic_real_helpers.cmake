# Shared steps of the schematic cases with the pinned KiCad 10. The case sets
# real_case to the name of its directory.
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/schematic_helpers.cmake" NO_POLICY_SCOPE)
foreach(required CLI REAL_KICAD_CLI REAL_KICAD_SHARE NETS_EXE)
  if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
    message(FATAL_ERROR "${required} is required")
  endif()
endforeach()
# One command of Copperline starts KiCad more than one time, and each start has 25
# seconds. In the hosted run 51652703371, the usual 30 seconds stopped a correct
# command.
set(CP_RUN_TIMEOUT 60)
set(base "${WORK}/${real_case}")
cp_make_empty("${base}")
file(MAKE_DIRECTORY "${base}/empty" "${base}/cwd" "${base}/profile/10.0")
# A clean profile has the library tables of the installation only.
foreach(name IN ITEMS sym-lib-table fp-lib-table)
  file(COPY_FILE "${REAL_KICAD_SHARE}/template/${name}"
    "${base}/profile/10.0/${name}")
endforeach()

set(profile profile)

# The same rows for the named libraries only. The electrical rules check loads
# each library of the tables, and that takes most of its time.
function(short_profile)
  file(MAKE_DIRECTORY "${base}/short/10.0")
  foreach(name IN ITEMS sym-lib-table fp-lib-table)
    file(STRINGS "${base}/profile/10.0/${name}" rows ENCODING UTF-8)
    set(text "(${name}\n  (version 7)\n")
    string(REPLACE "-" "_" text "${text}")
    foreach(row IN LISTS rows)
      foreach(library IN LISTS ARGN)
        string(FIND "${row}" "(name \"${library}\")" at)
        if(NOT at EQUAL -1)
          string(APPEND text "${row}\n")
        endif()
      endforeach()
    endforeach()
    file(WRITE "${base}/short/10.0/${name}" "${text})\n")
  endforeach()
endfunction()

function(copperline label status)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "PATH=${base}/empty" "ProgramFiles=${base}/empty"
    "KICAD_CLI=${REAL_KICAD_CLI}" "KICAD_SHARE=${REAL_KICAD_SHARE}"
    "COPPERLINE_KICAD_TIMEOUT_MS=25000" "${CLI}" ${ARGN})
  cp_assert_eq("${result}" "${status}" "${label}: exit (${err}) ${out}")
  cp_assert_empty_stderr("${err}" "${label}")
  set(out "${out}" PARENT_SCOPE)
endfunction()

function(kicad label)
  cp_run("${base}/cwd" out err result "${CMAKE_COMMAND}" -E env
    "KICAD_CONFIG_HOME=${base}/${profile}"
    "KICAD10_SYMBOL_DIR=${REAL_KICAD_SHARE}/symbols"
    "KICAD10_FOOTPRINT_DIR=${REAL_KICAD_SHARE}/footprints"
    "${REAL_KICAD_CLI}" ${ARGN})
  cp_assert_eq("${result}" "0" "${label}: KiCad exit (${err}) ${out}")
endfunction()

# The nets of KiCad, one line for each net, in the form of the test reader.
function(kicad_nets directory name out_nets out_components)
  kicad("${name}: netlist" sch export netlist --format kicadxml --output
    "${base}/netlist.xml" "${directory}/${name}.kicad_sch")
  file(READ "${base}/netlist.xml" text)
  string(REGEX REPLACE ";" "," text "${text}")
  string(REGEX MATCHALL "<net code=[^\n]*\n([^\n]*<node [^\n]*\n)*" nets
    "${text}")
  set(lines "")
  foreach(net IN LISTS nets)
    string(REGEX MATCHALL "<node ref=\"[^\"]*\" pin=\"[^\"]*\"" nodes "${net}")
    list(TRANSFORM nodes REPLACE "<node ref=\"([^\"]*)\" pin=\"([^\"]*)\""
      "\\1.\\2")
    list(REMOVE_DUPLICATES nodes)
    list(SORT nodes)
    list(JOIN nodes " " line)
    list(APPEND lines "${line}")
  endforeach()
  list(SORT lines)
  list(JOIN lines "\n" lines)
  set(${out_nets} "${lines}\n" PARENT_SCOPE)
  # The components without the time and the path of this export.
  string(REGEX MATCH "<components>.*</components>" components "${text}")
  set(${out_components} "${components}" PARENT_SCOPE)
endfunction()

function(reader_nets directory name out_nets)
  cp_run("${base}/cwd" out err result "${NETS_EXE}" --nets "${directory}"
    "${name}")
  cp_assert_eq("${result}" "0" "${name}: reader (${err})")
  set(${out_nets} "${out}" PARENT_SCOPE)
endfunction()

# KiCad reports no violation of any kind.
function(electrical_rules directory name)
  kicad("${name}: ERC" sch erc --severity-all --format json --output
    "${base}/erc.json" "${directory}/${name}.kicad_sch")
  file(READ "${base}/erc.json" text)
  string(JSON sheets LENGTH "${text}" sheets)
  math(EXPR last "${sheets}-1")
  foreach(index RANGE ${last})
    string(JSON found GET "${text}" sheets ${index} violations)
    string(JSON count LENGTH "${found}")
    cp_assert_eq("${count}" "0" "${name}: ERC ${found}")
  endforeach()
endfunction()

# A re-save by KiCad keeps each net, field and identifier. The last argument has
# the nets of the reader if they are not equal to those of KiCad: KiCad gives
# each pin of the type no_connect its own net, also for pins at one point.
function(resave directory name before components label)
  file(GLOB sheets "${directory}/*.kicad_sch")
  foreach(sheet IN LISTS sheets)
    file(READ "${sheet}" text)
    string(REGEX MATCHALL "\\(uuid \"[^\"]*\"\\)" ids_before "${text}")
    kicad("${label}: re-save" sch upgrade --force "${sheet}")
    file(READ "${sheet}" text)
    cp_assert_match("${text}" "generator \"eeschema\"" "${label}: KiCad saved")
    string(REGEX MATCHALL "\\(uuid \"[^\"]*\"\\)" ids_after "${text}")
    list(SORT ids_before)
    list(SORT ids_after)
    cp_assert_eq("${ids_after}" "${ids_before}" "${label}: identifiers")
  endforeach()
  kicad_nets("${directory}" "${name}" after components_after)
  cp_assert_eq("${after}" "${before}" "${label}: nets after a re-save")
  cp_assert_eq("${components_after}" "${components}"
    "${label}: components after a re-save")
  reader_nets("${directory}" "${name}" read)
  set(expected "${before}")
  if(ARGC GREATER 5)
    set(expected "${ARGV5}")
  endif()
  cp_assert_eq("${read}" "${expected}" "${label}: reader after a re-save")
endfunction()

cp_snapshot("${REAL_KICAD_SHARE}/template" templates)
file(GLOB libraries "${REAL_KICAD_SHARE}/symbols/*")

# Ticket #16: the plan states the intent, and KiCad reads the same from the
# project. No note is permitted, so the names of the nets are equal too.
function(intent_check directory project)
  get_filename_component(label "${project}" NAME)
  copperline("${label}: intent" 0 generate expectation "${directory}/plan.json"
    --output "${directory}/expect.json")
  copperline("${label}: check" 0 check schematic "${project}" --expect
    "${directory}/expect.json")
  cp_json_assert_eq("${out}" "pass" "${label}: intent" verdict)
  cp_json_assert_eq("${out}" "0" "${label}: intent" differences count)
  cp_json_assert_eq("${out}" "0" "${label}: save" resave_differences count)
endfunction()

function(check_installation)
  cp_snapshot("${REAL_KICAD_SHARE}/template" templates_after)
  cp_assert_unchanged("${templates}" "${templates_after}" "installed tables")
  file(GLOB libraries_after "${REAL_KICAD_SHARE}/symbols/*")
  cp_assert_eq("${libraries_after}" "${libraries}" "installed libraries")
endfunction()
