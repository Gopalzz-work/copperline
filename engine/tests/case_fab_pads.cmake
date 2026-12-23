# All shapes of pads, a teardrop, the openings of the mask and the paste, and a
# part that is not fitted.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-pads")
set(p "${base}/package")
set(board "${fab_fixture}/fab-pads.kicad_pcb")
set(changed "${base}/changed.kicad_pcb")
function(cp_fab_pads)
  cp_make_empty("${p}")
  file(COPY "${fab_fixture}/pads/" DESTINATION "${p}")
endfunction()

cp_fab_pads()
cp_fab_check(3 "pads" "${p}" --board "${board}")
cp_json_assert_eq("${report}" "3" "only the drawings are missing" "failures_total")
foreach(check layers export drill connections copper outline openings placement bom clearance
    slot_width annular_width via_annular_width plated_hole_tolerance edge_clearance)
  cp_fab_expect_state("${report}" "${check}" "pass" "pads")
endforeach()

# Another shape or size of one pad on the board.
foreach(change
    "U1 pin A1;(chamfer_ratio 0.25);(chamfer_ratio 0.2)"
    "U1 pin A1;(at -6 -4 30);(at -6 -4 35)"
    "U1 pin A2;(chamfer top_right);(chamfer top_left)"
    "U1 pin A3;(rect_delta 0.5 0);(rect_delta 0.4 0)"
    "U1 pin A4;(rect_delta 0 0.6);(rect_delta 0 -0.6)"
    "U1 pin B1;(at -6 0);(at -6 0 90)"
    "U1 pin B3;(at 2 0 20);(at 2 0 25)"
    "U1 pin B4;(at 6 0 10);(at 6 0)"
    "U1 pin C1;(size 1.4 1.4);(size 1.4 1.5)"
    "U1 pin C3;(size 2.6 3.2);(size 2.6 3.3)"
    "U1 pin C4;(roundrect_rratio 0.1);(roundrect_rratio 0.2)")
  list(GET change 0 pad)
  list(GET change 1 old)
  list(GET change 2 new)
  file(COPY_FILE "${board}" "${changed}")
  cp_fab_change("${changed}" "${old}" "${new}")
  cp_fab_check(3 "${pad} with ${new}" "${p}" --board "${changed}")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "${pad}" "fab-pads-F_Cu.gtl" "${new}")
endforeach()

# A teardrop is a small filled zone.
file(COPY_FILE "${board}" "${changed}")
cp_fab_change("${changed}" "(xy 8.125 12.9)" "(xy 8.325 12.9)")
cp_fab_check(3 "teardrop" "${p}" --board "${changed}")
cp_fab_expect_failure("${report}" "copper" "fill_differs" "teardrop of GND" "" "teardrop")

# KiCad makes these openings. A file with openings at another place, without
# openings or with the openings of the other side can stop the assembly.
foreach(name F_Mask.gts F_Paste.gtp)
  cp_fab_pads()
  cp_fab_change("${p}/fab-pads-${name}" "X19800000Y-4000000D03*" "")
  cp_fab_draw("${p}/fab-pads-${name}" "X20000000Y-4000000D03*\n")
  cp_fab_check(3 "other opening in ${name}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "openings" "opening_missing" "R1 pin 2" "" "other opening")
  cp_fab_expect_failure("${report}" "openings" "opening_extra" "" "" "other opening in ${name}")
endforeach()
file(GLOB files "${fab_fixture}/pads/*_Mask.*" "${fab_fixture}/pads/*_Paste.gtp")
list(LENGTH files count)
cp_assert_eq("${count}" "3" "files with openings")
foreach(path IN LISTS files)
  get_filename_component(name "${path}" NAME)
  cp_fab_pads()
  file(READ "${path}" text)
  string(REGEX REPLACE "X[-0-9]+Y[-0-9]+D03[*]\n" "" text "${text}")
  file(WRITE "${p}/${name}" "${text}")
  cp_fab_check(3 "empty ${name}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "openings" "opening_missing" "" "" "empty ${name}")
endforeach()
cp_fab_pads()
cp_fab_change("${p}/fab-pads-F_Paste.gtp" "Paste,Top" "Paste,Bot")
cp_fab_change("${p}/fab-pads-B_Paste.gbp" "Paste,Bot" "Paste,Top")
file(RENAME "${p}/fab-pads-F_Paste.gtp" "${p}/x")
file(RENAME "${p}/fab-pads-B_Paste.gbp" "${p}/fab-pads-F_Paste.gtp")
file(RENAME "${p}/x" "${p}/fab-pads-B_Paste.gbp")
cp_fab_check(3 "exchanged paste" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "openings" "opening_missing" "" "paste_top" "exchanged paste")

# The job file and the board without the paste file.
cp_fab_pads()
file(REMOVE "${p}/fab-pads-F_Paste.gtp" "${p}/fab-pads-job.gbrjob")
cp_fab_check(3 "no paste" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "files" "missing_file" "paste_top" "" "no paste")

# R2 is not fitted, so no machine may place it and no one may buy it.
cp_fab_pads()
file(APPEND "${p}/fab-pads-pos.csv" "\"R2\",\"330\",\"R_0603\",19.000000,-10.000000,0.000000,top\n")
file(APPEND "${p}/fab-pads-bom.csv" "\"R2\",\"330\",\"fab:R_0603\",\"1\",\"\",\"C23138\"\n")
cp_fab_check(3 "placed DNP part" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "placement" "part_not_fitted" "R2" "" "placed DNP part")
cp_fab_expect_failure("${report}" "bom" "part_not_fitted" "R2" "" "DNP part in the BOM")
message(STATUS "PASS installed_fab_pads")
