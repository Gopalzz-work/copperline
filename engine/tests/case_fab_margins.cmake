# A board with six copper layers, blind and buried vias, margins of the mask and
# the paste, holes without copper, a pad next to its copper and a net tie with
# pads that overlap.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_margins.cmake")
cp_fab_begin_margins("fab-margins")

cp_fab_margins()
cp_fab_check(3 "margins" "${p}" --board "${board}")
cp_json_assert_eq("${report}" "3" "only the drawings are missing" "failures_total")
foreach(check layers export drill connections copper outline openings placement bom
    clearance annular_width via_annular_width edge_clearance)
  cp_fab_expect_state("${report}" "${check}" "pass" "margins")
endforeach()

# The netlist does not have a hole that only has openings of the mask. Only the
# board can tell if it is a hole of the board. Also only the board can tell that a
# via has no copper.
cp_fab_check(3 "without the board" "${p}")
cp_fab_expect_reason("${report}" "drill" "missing_input" "--board" "without the board")
cp_fab_expect_reason("${report}" "connections" "missing_input" "--board" "without the board")
cp_fab_margin_file("-NPTH.drl" "X45.0Y-34.0" "X45.0Y-34.0\nX55.0Y-34.0" "added hole")
cp_fab_expect_failure("${report}" "drill" "hole_extra" "" "board" "added hole")
cp_fab_margin_file("-NPTH.drl" "X45.0Y-34.0\n" "" "hole left out")
cp_fab_expect_failure("${report}" "drill" "hole_missing" "" "" "hole left out")

# A blind or buried via goes from one named layer to another.
cp_fab_margin_file("-front-in1.drl" "Plated,1,2,Blind" "Plated,1,3,Blind" "longer blind via")
cp_fab_expect_failure("${report}" "drill" "hole_missing" "" "" "longer blind via")
cp_fab_expect_failure("${report}" "drill" "hole_extra" "" "" "longer blind via")
cp_fab_margin_file("-in1-in4.drl" "Plated,2,5,Buried" "Plated,2,7,Buried" "too many layers")
cp_fab_expect_failure("${report}" "layers" "layer_order" "fab-margins-in1-in4.drl" "" "too many layers")
cp_fab_margin_file(".d356" "S3L02L05" "S3L02L04" "shorter buried via")
cp_fab_expect_failure("${report}" "drill" "hole_missing" "" "" "shorter buried via")

# A via without its pad on an inner layer that nothing uses.
cp_fab_margin_board("(remove_unused_layers yes)" "(remove_unused_layers no)" "all layers used")
cp_fab_expect_failure("${report}" "copper" "via_differs" "" "" "all layers used")
cp_fab_expect_failure("${report}" "connections" "point_without_copper" "" "A" "all layers used")
cp_fab_margin_board("(remove_unused_layers yes)\n\t\t\t(keep_end_layers yes)" "(remove_unused_layers no)" "pad on all layers")
cp_fab_expect_failure("${report}" "copper" "pad_differs" "J1 pin 1" "" "pad on all layers")

# The pads of a net tie overlap, and one of them is in the zone of its net.
cp_fab_margin_board("(net_tie_pad_groups \"1, 2\")" "" "no net tie")
cp_fab_expect_failure("${report}" "connections" "short_circuit" "" "" "no net tie")

# Each margin changes the opening, and a covered via has none.
foreach(change
    "(solder_mask_margin -0.6)|(solder_mask_margin -0.4)|opening_missing|U1 pin 2|mask_top"
    "(solder_paste_margin -0.5)|(solder_paste_margin -0.4)|opening_missing|U1 pin 3|paste_top"
    "(tenting\n\t\t\t(front no)\n\t\t\t(back no)\n\t\t)||opening_extra||mask_top"
    "(tenting\n\t\t\t(front no)\n\t\t\t(back no)\n\t\t)||opening_extra||mask_bottom"
    "(front yes)|(front no)|opening_missing|A|mask_top")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  list(GET change 2 code)
  list(GET change 3 object)
  list(GET change 4 other)
  cp_fab_margin_board("${old}" "${new}" "${old}")
  cp_fab_expect_failure("${report}" "openings" "${code}" "${object}" "${other}" "${old} as ${new}")
endforeach()
foreach(change
    "(solder_mask_margin 0.1)|(solder_mask_margin 0.15)"
    "(solder_mask_margin 0.05)|(solder_mask_margin 0.08)"
    "(solder_paste_margin_ratio -0.1)|(solder_paste_margin_ratio -0.15)"
    "(solder_paste_margin_ratio -0.05)|(solder_paste_margin_ratio -0.08)"
    "(pad_to_mask_clearance 0.02)|(pad_to_mask_clearance 0.05)"
    "(pad_to_paste_clearance -0.03)|(pad_to_paste_clearance -0.06)")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  cp_fab_margin_board("${old}" "${new}" "${old}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "" "${old} as ${new}")
endforeach()

# The size of an opening in the file, also where the pad has round parts.
foreach(change
    "F_Mask.gts|%ADD13O,1.200000X2.200000*%|%ADD13O,1.200000X2.260000*%|U1 pin 7"
    "F_Mask.gts|%ADD12RoundRect,0.350000X|%ADD12RoundRect,0.450000X|U1 pin 6"
    "F_Paste.gtp|%ADD10R,0.940000X0.940000*%|%ADD10R,0.940000X0.040000*%|U1 pin 1"
    "F_Paste.gtp|%ADD16FreePoly1,0.000000*%|%ADD16FreePoly1,90.000000*%|U1 pin 9"
    "F_Paste.gtp|%ADD20FreePoly2,0.000000*%|%ADD20C,0.440000*%|U3 pin 1"
    "B_Mask.gbs|%ADD15C,2.040000*%|%ADD15C,1.040000*%|J1 pin 2")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 name)
  list(GET change 1 old)
  list(GET change 2 new)
  list(GET change 3 object)
  cp_fab_margin_file("-${name}" "${old}" "${new}" "${new}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "${object}" "${new}")
endforeach()

# The same for a via that the mask does not cover.
foreach(change
    "F_Mask.gts|%ADD30C,0.840000*%|%ADD30C,5.000000*%"
    "F_Mask.gts|%ADD30C,0.840000*%|%ADD30C,0.100000*%"
    "B_Mask.gbs|D16*\n|")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 name)
  list(GET change 1 old)
  list(GET change 2 new)
  cp_fab_margin_file("-${name}" "${old}" "${new}" "via opening ${new}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "A" "via opening ${new} in ${name}")
endforeach()

# Openings that are not at a pad: an area, a line and an opening at a via that
# the mask covers.
set(area "G36*\nX50000000Y-20000000D02*\nG01*\nX52000000Y-20000000D01*\nX52000000Y-22000000D01*\nX50000000Y-20000000D01*\nG37*\n")
set(line "%ADD90C,0.3*%\nD90*\nX50000000Y-20000000D02*\nG01*\nX52000000Y-20000000D01*\n")
set(via "%ADD90C,0.84*%\nD90*\nX32000000Y-14000000D03*\n")
foreach(name F_Mask.gts B_Mask.gbs F_Paste.gtp)
  foreach(added area line via)
    cp_fab_margin_file("-${name}" "M02*" "${${added}}M02*" "${added} in ${name}")
    cp_fab_expect_failure("${report}" "openings" "opening_extra" "" "" "${added} in ${name}")
  endforeach()
endforeach()
cp_fab_margin_file("-F_Mask.gts" "X40000000Y-14000000D03*" "" "covered via")
cp_fab_expect_failure("${report}" "openings" "opening_missing" "A" "mask_top" "covered via")

# When the board has drawings on the layer, or when KiCad joins the openings, an
# area has no result. It is never a pass, and a flash is still a failure.
set(rect "(gr_rect\n\t\t(start 0 0)")
set(circle "(gr_circle (center 51 21) (end 52 21) (stroke (width 0) (type solid)) (fill yes) (layer \"F.Mask\"))")
set(text "(gr_text \"X\" (at 51 21 0) (layer \"F.Mask\") (effects (font (size 1 1) (thickness 0.15))))")
string(CONCAT zone "(zone (net \"\") (layer \"F.Mask\") (hatch edge 0.5) (connect_pads (clearance 0.3))"
  " (min_thickness 0.25) (fill yes) (polygon (pts (xy 50 20) (xy 52 20) (xy 52 22))))")
set(track "(segment (start 8 14) (end 8 34) (width 0.25) (layers \"F.Cu\" \"F.Mask\") (net \"A\"))")
foreach(change "${rect}|${circle} ${rect}" "${rect}|${text} ${rect}" "${rect}|${zone} ${rect}"
    "${rect}|${track} ${rect}" "(pad_to_mask_clearance 0.02)|(pad_to_mask_clearance 0.02) (solder_mask_min_width 0.2)")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  foreach(added area via)
    cp_fab_margins()
    file(COPY_FILE "${board}" "${changed}")
    cp_fab_change("${changed}" "${old}" "${new}")
    cp_fab_change("${p}/fab-margins-F_Mask.gts" "M02*" "${${added}}M02*")
    cp_fab_check(3 "${added} with ${new}" "${p}" --board "${changed}")
    if(added STREQUAL "area")
      cp_fab_expect_reason("${report}" "openings" "opening_graphics" "fab-margins-F_Mask.gts" "${new}")
    else()
      cp_fab_expect_failure("${report}" "openings" "opening_extra" "" "mask_top" "${new}")
    endif()
  endforeach()
endforeach()

# An object that erases a part of the image, and an image with the wrong
# polarity. The check cannot compare such a file.
foreach(change
    "outline|Edge_Cuts.gm1|M02*|%LPC*%\nX30000000Y0D02*\nX40000000Y0D01*\nM02*"
    "outline|Edge_Cuts.gm1|%TF.SameCoordinates|%TF.FilePolarity,Negative*%\n%TF.SameCoordinates"
    "copper|In2_Cu.g2|FilePolarity,Positive|FilePolarity,Negative"
    "copper|In2_Cu.g2|M02*|%LPC*%\nD10*\nX30000000Y0D03*\nM02*"
    "openings|F_Mask.gts|FilePolarity,Negative|FilePolarity,Positive"
    "openings|F_Paste.gtp|FilePolarity,Positive|FilePolarity,Negative"
    "silk_clearance|F_Silkscreen.gto|FilePolarity,Positive|FilePolarity,Negative")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 check)
  list(GET change 1 name)
  list(GET change 2 old)
  list(GET change 3 new)
  cp_fab_margin_file("-${name}" "${old}" "${new}" "${new} in ${name}")
  cp_fab_expect_state("${report}" "${check}" "not_checked" "${new} in ${name}")
  if(check STREQUAL "outline")
    foreach(limit outline board_length board_width edge_clearance)
      cp_fab_expect_reason("${report}" "${limit}" "clear_image" "fab-margins-${name}" "${new} in ${name}")
    endforeach()
  endif()
endforeach()

# KiCad writes a slash in a value as {slash}.
cp_fab_margin_board("4k7{slash}2W" "4k7{slash}3W" "other value")
cp_fab_expect_failure("${report}" "placement" "part_value" "U2" "" "other value")
cp_fab_expect_failure("${report}" "bom" "part_value" "U2" "" "other value")

# The board does not say if the mask covers the vias on the top. The answer of the
# next list of the setup, which has the same names, is not the answer.
cp_fab_margin_board("\t\t(tenting\n\t\t\t(front yes)\n\t\t\t(back yes)" "\t\t(tenting\n\t\t\t(back yes)"
  "no setting for vias")
cp_fab_expect_state("${report}" "openings" "pass" "no setting for vias")

message(STATUS "PASS installed_fab_margins")
