# F2 and the export of KiCad: two exports of one board are equal after the
# removal of their dates, and the check accepts the files of the real KiCad.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
if(NOT DEFINED REAL_KICAD_CLI OR NOT EXISTS "${REAL_KICAD_CLI}")
  message(FATAL_ERROR "REAL_KICAD_CLI is required")
endif()
cp_fab_begin("fab-real-kicad")
set(layers "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts")

function(cp_fab_kicad home)
  cp_make_empty("${home}")
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env "HOME=${home}" "XDG_CONFIG_HOME=${home}"
      "KICAD_CONFIG_HOME=${home}" "TMPDIR=${home}" "LC_ALL=C" "${REAL_KICAD_CLI}" ${ARGN}
    WORKING_DIRECTORY "${base}/cwd"
    RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error TIMEOUT 60)
  if(NOT "${result}" STREQUAL "0")
    message(FATAL_ERROR "KiCad failed: ${ARGN}\n${output}${error}")
  endif()
endfunction()

# Export the complete package of a board.
function(cp_fab_export board package)
  cp_make_empty("${package}")
  set(home "${base}/home")
  cp_fab_kicad("${home}" pcb export gerbers -l "${layers}" ${ARGN} -o "${package}/" "${board}")
  set(origin)
  if("--use-drill-file-origin" IN_LIST ARGN)
    set(origin --drill-origin plot)
  endif()
  cp_fab_kicad("${home}" pcb export drill --excellon-separate-th ${origin} -o "${package}/" "${board}")
  set(origin)
  if("--use-drill-file-origin" IN_LIST ARGN)
    set(origin --use-drill-file-origin)
  endif()
  cp_fab_kicad("${home}" pcb export pos --format csv --units mm ${origin} -o "${package}/fab-mini-pos.csv" "${board}")
  cp_fab_kicad("${home}" pcb export ipcd356 -o "${package}/fab-mini.d356" "${board}")
  cp_fab_kicad("${home}" pcb export step -o "${package}/fab-mini.step" "${board}")
  cp_fab_kicad("${home}" pcb export pdf --mode-single -l F.Fab,F.Courtyard,Edge.Cuts
    -o "${package}/fab-mini-assembly.pdf" "${board}")
  cp_fab_kicad("${home}" pcb render --side top -o "${package}/fab-mini-top.png" "${board}")
  # The board has no schematic for a BOM.
  file(COPY_FILE "${fab_fixture}/mini/fab-mini-bom.csv" "${package}/fab-mini-bom.csv")
endfunction()

cp_fab_export("${fab_board}" "${base}/first")
# A new second gives other dates.
execute_process(COMMAND "${CMAKE_COMMAND}" -E sleep 1.1)
cp_fab_export("${fab_board}" "${base}/second")
cp_fab_run(0 "two exports" check same-package "${base}/first" "${base}/second")
# KiCad draws other pixels each time, so the picture is not compared. All other
# files are.
string(JSON pictures LENGTH "${report}" "not_compared")
string(JSON compared GET "${report}" "compared")
math(EXPR total "${compared}+${pictures}")
cp_assert_eq("${total}" "20" "two exports")
if(pictures GREATER 0)
  cp_assert_eq("${pictures}" "1" "two exports")
  cp_json_assert_eq("${report}" "fab-mini-top.png" "two exports" "not_compared" 0 "file")
endif()
foreach(name fab-mini-F_Cu.gtl fab-mini-PTH.drl fab-mini-job.gbrjob)
  file(SHA256 "${base}/first/${name}" first)
  file(SHA256 "${base}/second/${name}" second)
  if("${first}" STREQUAL "${second}")
    message(FATAL_ERROR "The two exports of ${name} have the same date")
  endif()
endforeach()

# A slot of KiCad as a route is the same slot.
cp_make_empty("${base}/route")
file(COPY "${base}/first/" DESTINATION "${base}/route")
file(GLOB drills "${base}/route/*.drl")
file(REMOVE ${drills})
cp_fab_kicad("${base}/home" pcb export drill --excellon-separate-th --excellon-oval-format route
  -o "${base}/route/" "${fab_board}")
file(READ "${base}/route/fab-mini-PTH.drl" text)
cp_fab_expect_text("${text}" "G01X24.0Y-14.5" "export of a route")
cp_fab_check(3 "export of a route" "${base}/route" --board "${fab_board}")
cp_json_assert_on("${report}" "export of a route" "ok")
cp_fab_expect_state("${report}" "drill" "pass" "export of a route")

cp_fab_check(3 "export of KiCad" "${base}/first" --board "${fab_board}")
cp_json_assert_on("${report}" "export of KiCad" "ok")
foreach(check files layers export drill connections copper outline placement bom)
  cp_fab_expect_state("${report}" "${check}" "pass" "export of KiCad")
endforeach()

# The files of the fixture are what KiCad exports, except for their dates.
cp_fab_package("${base}/fixture")
cp_fab_run(0 "fixture" check same-package "${base}/first" "${base}/fixture")

# All files can use the drill origin of the board.
file(COPY_FILE "${fab_board}" "${base}/fab-mini.kicad_pcb")
cp_fab_change("${base}/fab-mini.kicad_pcb" "(setup" "(setup (aux_axis_origin 3 19)")
cp_fab_export("${base}/fab-mini.kicad_pcb" "${base}/origin" --use-drill-file-origin)
cp_fab_check(3 "drill origin" "${base}/origin" --board "${base}/fab-mini.kicad_pcb")
cp_json_assert_on("${report}" "drill origin" "ok")
foreach(check export drill connections copper outline placement)
  cp_fab_expect_state("${report}" "${check}" "pass" "drill origin")
endforeach()

# L10: KiCad fills the zones again with another clearance. The export then has
# other copper than the approved board.
file(COPY_FILE "${fab_board}" "${base}/fab-mini.kicad_pcb")
cp_fab_change("${base}/fab-mini.kicad_pcb" "(clearance 0.25)" "(clearance 0.35)")
cp_fab_export("${base}/fab-mini.kicad_pcb" "${base}/refill" --check-zones)
cp_fab_check(3 "filled again" "${base}/refill" --board "${base}/fab-mini.kicad_pcb")
cp_fab_expect_failure("${report}" "copper" "fill_differs" "zone of GND" "" "filled again")
message(STATUS "PASS installed_fab_real_kicad")
