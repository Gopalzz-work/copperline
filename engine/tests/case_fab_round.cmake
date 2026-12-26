# A board with a round outline, cutouts, a net tie and parts in one BOM row. Its
# files have the drill origin of the board as their origin.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-round")
set(p "${base}/package")
set(board "${fab_fixture}/fab-round.kicad_pcb")
function(cp_fab_round)
  cp_make_empty("${p}")
  file(COPY "${fab_fixture}/round/" DESTINATION "${p}")
endfunction()
function(cp_fab_other_board old new label)
  file(COPY_FILE "${board}" "${base}/other.kicad_pcb")
  cp_fab_change("${base}/other.kicad_pcb" "${old}" "${new}")
  cp_fab_check(3 "${label}" "${p}" --board "${base}/other.kicad_pcb")
  set(report "${report}" PARENT_SCOPE)
endfunction()

# The only failures are the drawings that this package does not have.
cp_fab_round()
cp_fab_check(3 "round board" "${p}" --board "${board}")
foreach(check layers export drill connections outline placement bom board_length board_width
    track_width clearance hole_size via_diameter edge_clearance silk_clearance)
  cp_fab_expect_state("${report}" "${check}" "pass" "round board")
endforeach()
foreach(axis "x;3" "y;27")
  list(GET axis 0 name)
  list(GET axis 1 value)
  cp_json_assert_eq("${report}" "${value}" "round board" "gerber_origin" "${name}")
endforeach()
# The copper of the net tie is a drawing, so the comparison cannot explain it.
cp_fab_expect_reason("${report}" "copper" "copper_graphics" "fab-round-F_Cu.gtl" "round board")

# Another outline of the board: the circle, the round corners and the triangle.
cp_fab_other_board("(end 27 15)" "(end 27.1 15)" "larger circle")
cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "larger circle")
cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "larger circle")
cp_fab_other_board("(end 14 17)" "(end 14.2 17)" "larger cutout")
cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "larger cutout")
cp_fab_other_board("(xy 17.5 16.5)" "(xy 17.5 16)" "other triangle")
cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "other triangle")
cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "other triangle")

# Another line at the round corners of the cutout, inside of its box: a straight line for an
# arc, an arc with another radius, and an arc in the other direction.
foreach(change
    "G75*\nG02*\nX8500000Y13000000I500000J0D01*|X8500000Y13000000D01*|line"
    "X8500000Y13000000I500000J0D01*|X8500000Y13000000I510000J-10000D01*|radius"
    "G02*\nX11000000Y12500000I0J-500000D01*|G03*\nX11000000Y12500000I500000J0D01*|direction")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  list(GET change 2 name)
  cp_fab_round()
  cp_fab_change("${p}/fab-round-Edge_Cuts.gm1" "${old}" "${new}")
  cp_fab_check(3 "other ${name}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "other ${name}")
  cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "other ${name}")
endforeach()

# The start and the end of an arc have different distances from its middle.
foreach(change
    "X8000000Y12500000D01*\nG75*|X9800000Y12500000D01*\nG75*|start"
    "X8500000Y13000000I500000J0D01*|X8000000Y13000000I500000J0D01*|end"
    "X11000000Y12500000I0J-500000D01*|X11000000Y12500000I0J-400000D01*|middle")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  list(GET change 2 name)
  cp_fab_round()
  cp_fab_change("${p}/fab-round-Edge_Cuts.gm1" "${old}" "${new}")
  cp_fab_check(3 "uneven ${name}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "files" "unreadable_file" "" "" "uneven ${name}")
  cp_fab_expect_state("${report}" "outline" "not_checked" "uneven ${name}")
endforeach()

# The cutout as a polygon with four arcs. The last arc is first the one of the
# round corners, and then not.
set(before "(gr_rect\n\t\t(start 11 14)\n\t\t(end 14 17)\n\t\t(radius 0.5)")
foreach(mid "(mid 11.146447 16.853553)" "(mid 11.2 16.8)")
  file(COPY_FILE "${board}" "${base}/changed.kicad_pcb")
  cp_fab_change("${base}/changed.kicad_pcb" "${before}" "(gr_poly\n\t\t(pts
\t\t\t(arc\n\t\t\t\t(start 11 14.5)\n\t\t\t\t(mid 11.146447 14.146447)\n\t\t\t\t(end 11.5 14)\n\t\t\t)
\t\t\t(arc\n\t\t\t\t(start 13.5 14)\n\t\t\t\t(mid 13.853553 14.146447)\n\t\t\t\t(end 14 14.5)\n\t\t\t)
\t\t\t(arc\n\t\t\t\t(start 14 16.5)\n\t\t\t\t(mid 13.853553 16.853553)\n\t\t\t\t(end 13.5 17)\n\t\t\t)
\t\t\t(arc\n\t\t\t\t(start 11.5 17)\n\t\t\t\t${mid}\n\t\t\t\t(end 11 16.5)\n\t\t\t)\n\t\t)")
  cp_fab_round()
  cp_fab_check(3 "arcs with ${mid}" "${p}" --board "${base}/changed.kicad_pcb")
  if(mid MATCHES "11[.]2 ")
    cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "arcs with ${mid}")
    cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "arcs with ${mid}")
  else()
    cp_fab_expect_state("${report}" "outline" "pass" "arcs with ${mid}")
  endif()
endforeach()

# The top of the triangle as a curve. Its two inner points are first on the
# straight line, and then not.
set(corner "(xy 16 14) (xy 19 14) (xy 17.5 16.5)")
set(open "(stroke\n\t\t\t(width 0.05)\n\t\t\t(type default)\n\t\t)\n\t\t(fill no)\n\t\t(layer \"Edge.Cuts\")")
foreach(inner "(xy 17 14) (xy 18 14)" "(xy 17 14) (xy 18 14.1)")
  file(COPY_FILE "${board}" "${base}/changed.kicad_pcb")
  cp_fab_change("${base}/changed.kicad_pcb" "(gr_poly\n\t\t(pts\n\t\t\t${corner}\n\t\t)" "(gr_curve\n\t\t(pts\n\t\t\t(xy 16 14) ${inner} (xy 19 14)\n\t\t)
\t\t${open}
\t\t(uuid \"71000000-0000-4000-8001-000000000037\")
\t)
\t(gr_line\n\t\t(start 19 14)\n\t\t(end 17.5 16.5)
\t\t${open}
\t\t(uuid \"71000000-0000-4000-8001-000000000038\")
\t)
\t(gr_line\n\t\t(start 17.5 16.5)\n\t\t(end 16 14)")
  cp_fab_round()
  cp_fab_check(3 "curve ${inner}" "${p}" --board "${base}/changed.kicad_pcb")
  if(inner MATCHES "14[.]1")
    cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "curve ${inner}")
    cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "curve ${inner}")
  else()
    cp_fab_expect_state("${report}" "outline" "pass" "curve ${inner}")
  endif()
endforeach()

# Positions in the report are positions of the board, not of the file.
cp_fab_other_board("(at 22.5 20)" "(at 22.5 20.4)" "moved via")
cp_fab_expect_failure("${report}" "drill" "hole_extra" "" "board" "moved via")
if(NOT "${report}" MATCHES "\"code\":\"hole_extra\"[^}]*\"x\":22[.]5,\"y\":20,")
  message(FATAL_ERROR "The position is not a position of the board: ${report}")
endif()

# The outer via of the board can lose its copper on layers without a connection, so
# its position cannot give the origin of the files. The drill origin of the board
# does. Then an extra pad in a file is the only difference.
cp_fab_round()
set(flash "%TA.AperFunction,ViaPad*%\n%ADD90C,0.800000*%\n%TD*%\nD90*\nX3000000Y15000000D03*\n")
cp_fab_draw("${p}/fab-round-F_Cu.gtl" "${flash}")
cp_fab_draw("${p}/fab-round-B_Cu.gbl" "${flash}")
cp_fab_change("${p}/fab-round-PTH.drl" "X19.5Y16.8\n" "X19.5Y16.8\nX3.0Y15.0\n")
cp_fab_change("${p}/fab-round.d356" "\n999"
  "\n317N/C              VIA        MD0157PA00X+001181Y+005906X0315Y0000R000 S3      \n999")
file(COPY_FILE "${board}" "${base}/other.kicad_pcb")
cp_fab_change("${base}/other.kicad_pcb" "\t(via\n\t\t(at 22.5 10.2)" "\t(via
\t\t(at 6 12)
\t\t(size 0.8)
\t\t(drill 0.4)
\t\t(layers \"F.Cu\" \"B.Cu\")
\t\t(remove_unused_layers yes)
\t\t(keep_end_layers no)
\t\t(net \"\")
\t\t(uuid \"71000000-0000-4000-8001-000000000039\")
\t)
\t(via\n\t\t(at 22.5 10.2)")
cp_fab_check(3 "via without its layers" "${p}" --board "${base}/other.kicad_pcb")
cp_json_assert_eq("${report}" "3" "via without its layers" "failures_total")
foreach(check drill connections outline placement)
  cp_fab_expect_state("${report}" "${check}" "pass" "via without its layers")
endforeach()
foreach(axis "x;3" "y;27")
  list(GET axis 0 name)
  list(GET axis 1 value)
  cp_json_assert_eq("${report}" "${value}" "via without its layers" "gerber_origin" "${name}")
endforeach()

# When the board has another drill origin now, the objects still give the origin.
cp_fab_round()
cp_fab_other_board("(aux_axis_origin 3 27)" "(aux_axis_origin 4 20)" "other drill origin")
foreach(check drill connections outline placement)
  cp_fab_expect_state("${report}" "${check}" "pass" "other drill origin")
endforeach()

# Without copper on the board, nothing says which origin the files have.
cp_fab_round()
file(READ "${board}" text)
string(FIND "${text}" "\n\t(footprint" start)
string(FIND "${text}" "\n\t(gr_" end)
if(start GREATER end)
  message(FATAL_ERROR "The fixture has another order")
endif()
string(SUBSTRING "${text}" 0 ${start} head)
string(REGEX MATCHALL "\n\t[(]gr_[a-z]+\n.*" tail "${text}")
string(REGEX REPLACE "\n\t[(](via|segment|zone)\n.*" "\n)\n" tail "${tail}")
file(WRITE "${base}/other.kicad_pcb" "${head}${tail}")
foreach(layer F_Cu.gtl B_Cu.gbl)
  file(READ "${p}/fab-round-${layer}" text)
  string(REGEX REPLACE "(G04 APERTURE END LIST[*]\n).*" "\\1M02*\n" text "${text}")
  file(WRITE "${p}/fab-round-${layer}" "${text}")
endforeach()
cp_fab_check(3 "no copper" "${p}" --board "${base}/other.kicad_pcb")
foreach(check outline copper drill)
  cp_fab_expect_reason("${report}" "${check}" "nothing_examined" "copper" "no copper")
endforeach()
if("${report}" MATCHES "\"(outline_missing|outline_extra|copper_extra)\"")
  message(FATAL_ERROR "A board without copper has a failure of its position: ${report}")
endif()

# The filled copper of a zone gives the origin alone. Without the zone on the
# board, this copper is extra.
string(REGEX REPLACE "\n[)]\n\$" "" text "${head}${tail}")
set(zone "${text}
\t(zone\n\t\t(net \"\")\n\t\t(layer \"F.Cu\")\n\t\t(uuid \"71000000-0000-4000-8001-000000000040\")
\t\t(hatch edge 0.5)\n\t\t(connect_pads\n\t\t\t(clearance 0.25)\n\t\t)\n\t\t(min_thickness 0.25)
\t\t(fill yes\n\t\t\t(thermal_gap 0.3)\n\t\t\t(thermal_bridge_width 0.3)\n\t\t)
\t\t(polygon\n\t\t\t(pts\n\t\t\t\t(xy 10 8) (xy 10 10) (xy 12 10)\n\t\t\t)\n\t\t)
\t\t(filled_polygon\n\t\t\t(layer \"F.Cu\")\n\t\t\t(pts\n\t\t\t\t(xy 10 8) (xy 10 10) (xy 12 10)\n\t\t\t)\n\t\t)
\t)\n)\n")
cp_fab_draw("${p}/fab-round-F_Cu.gtl"
  "G36*\nX7000000Y19000000D02*\nX7000000Y17000000D01*\nX9000000Y17000000D01*\nX7000000Y19000000D01*\nG37*\n")
cp_fab_check(3 "extra zone" "${p}" --board "${base}/other.kicad_pcb")
cp_fab_expect_failure("${report}" "copper" "copper_extra" "" "" "extra zone")
cp_fab_expect_reason("${report}" "outline" "nothing_examined" "copper" "extra zone")
file(WRITE "${base}/other.kicad_pcb" "${zone}")
cp_fab_check(3 "only a zone" "${p}" --board "${base}/other.kicad_pcb")
foreach(check outline copper)
  cp_fab_expect_state("${report}" "${check}" "pass" "only a zone")
endforeach()
cp_json_assert_eq("${report}" "27" "only a zone" "gerber_origin" "y")

# Without the net tie, the copper connects two nets.
cp_fab_round()
cp_fab_other_board("(net_tie_pad_groups \"1,2\")" "" "no net tie")
cp_fab_expect_failure("${report}" "connections" "short_circuit" "" "" "no net tie")

# One row of the BOM has the parts R1 to R3.
foreach(change "R1-R2;bom_part_missing;R3" "R1-R4;bom_part_extra;R4" "R1-C3;bom_part_extra;R1-C3")
  list(GET change 0 range)
  list(GET change 1 code)
  list(GET change 2 part)
  cp_fab_round()
  cp_fab_change("${p}/fab-round-bom.csv" "R1-R3" "${range}")
  cp_fab_check(3 "${range}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "bom" "${code}" "${part}" "" "${range}")
endforeach()
cp_fab_round()
cp_fab_change("${p}/fab-round-bom.csv" "R1-R3" "R3-R1")
cp_fab_check(3 "R3-R1" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "files" "unreadable_file" "fab-round-bom.csv" "" "R3-R1")
cp_fab_expect_state("${report}" "bom" "not_checked" "R3-R1")

# An outline with a gap and copper outside of the outline.
cp_fab_round()
cp_fab_change("${p}/fab-round-Edge_Cuts.gm1" "X16000000Y13000000D01*" "X15700000Y13000000D01*\nX16000000Y13000000D02*")
cp_fab_check(3 "open outline" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "edge_clearance" "open_outline" "outline" "" "open outline")
cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "open outline")
cp_fab_round()
cp_fab_change("${p}/fab-round-B_Cu.gbl" "M02*" "%LPD*%\nD10*\nX40000000Y0D03*\nM02*")
cp_fab_check(3 "copper outside" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "edge_clearance" "outside_board" "" "fab-round-B_Cu.gbl" "copper outside")
cp_fab_expect_failure("${report}" "copper" "copper_extra" "" "fab-round-B_Cu.gbl" "copper outside")

# A clear image removes copper. The check does not calculate that, so it does
# not judge the copper at all.
cp_fab_round()
cp_fab_change("${p}/fab-round-B_Cu.gbl" "M02*" "%LPC*%\nD10*\nX19500000Y10000000D03*\nM02*")
cp_fab_check(3 "clear image" "${p}" --board "${board}")
foreach(check connections copper outline placement track_width clearance edge_clearance)
  cp_fab_expect_state("${report}" "${check}" "not_checked" "clear image")
endforeach()

# Coordinates with fewer decimals are not the coordinates of the board.
cp_fab_round()
file(READ "${p}/fab-round-B_Cu.gbl" text)
string(REPLACE "%FSLAX46Y46*%" "%FSLAX45Y45*%" text "${text}")
string(REGEX REPLACE "([XY]-?[0-9]*)0([XYDIJ])" "\\1\\2" text "${text}")
string(REGEX REPLACE "([XY]-?[0-9]*)0([XYDIJ])" "\\1\\2" text "${text}")
file(WRITE "${p}/fab-round-B_Cu.gbl" "${text}")
cp_fab_check(3 "five decimals" "${p}" --board "${board}")
cp_fab_expect_reason("${report}" "copper" "rounded_coordinates" "fab-round-B_Cu.gbl" "five decimals")
cp_fab_expect_state("${report}" "placement" "not_checked" "five decimals")
message(STATUS "PASS installed_fab_round")
