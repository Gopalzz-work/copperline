# The arguments of the fabrication commands.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-usage")
set(p "${base}/package")
cp_fab_package("${p}")
foreach(command
    "check;package"
    "check;package;${p}"
    "check;package;${p};--profile"
    "check;package;${p};--profile;${fab_jlcpcb};extra"
    "check;package;${p};--profile;${fab_jlcpcb};--profile;${fab_jlcpcb}"
    "check;package;${p};--profile;${fab_jlcpcb};--output;x"
    "check;package;${p};--profile;--board"
    "check;same-package;${p}"
    "check;fab-profile"
    "check;fab-profile;${fab_jlcpcb};--board;x"
    "check;rotations"
    "export;placement;${p}/fab-mini-pos.csv;--rotations;${fab_fixture}/rotations.json"
    "export;placement;${p}/fab-mini-pos.csv;--output;${base}/x.csv")
  cp_fab_expect_error("usage" "${command}" ${command})
  cp_json_assert_match("${report}" "Usage: copperline (check|export) " "usage text")
endforeach()
cp_fab_expect_error("unreadable_input" "no profile" check fab-profile "${base}/none.json")
cp_fab_expect_error("unreadable_input" "no package" check same-package "${p}" "${base}/none")
cp_fab_run(2 "no package directory" check package "${base}/none" --profile "${fab_jlcpcb}")
cp_json_assert_off("${report}" "no package directory" "ok")
cp_fab_run(2 "no board" check package "${p}" --profile "${fab_jlcpcb}" --board "${base}/none.kicad_pcb")
cp_json_assert_off("${report}" "no board" "ok")
# An empty package has no pass at all.
cp_make_empty("${p}")
cp_fab_check(3 "empty package" "${p}" --board "${fab_board}")
cp_json_assert_off("${report}" "empty package" "ok")
string(JSON count LENGTH "${report}" "checks")
math(EXPR last "${count}-1")
foreach(i RANGE ${last})
  string(JSON state GET "${report}" "checks" ${i} "state")
  string(JSON check GET "${report}" "checks" ${i} "check")
  if("${state}" STREQUAL "pass")
    message(FATAL_ERROR "The check ${check} passes for an empty package")
  endif()
endforeach()
message(STATUS "PASS installed_fab_usage")
