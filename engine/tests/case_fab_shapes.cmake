# Shapes that are almost correct: the opening of a turned pad with cut corners, a
# straight side of a large round rectangle, a point in the outline, the sides of a
# filled drawing, and the legend without its mask.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-shapes")
set(p "${base}/package")
set(changed "${base}/changed.kicad_pcb")
function(cp_fab_copy name)
  cp_make_empty("${p}")
  file(COPY "${fab_fixture}/${name}/" DESTINATION "${p}")
endfunction()

# Pad A1 of U1 has two cut corners and an angle of 30 degrees. The first opening
# is the pad without its cuts, and the other ones are too small.
foreach(size "2.000000X1.400000" "1.800000X1.200000" "1.600000X1.000000")
  foreach(name F_Mask.gts F_Paste.gtp)
    cp_fab_copy(pads)
    cp_fab_change("${p}/fab-pads-${name}" "%ADD10FreePoly0,30.000000*%" "%ADD10RotRect,${size}X30.000000*%")
    cp_fab_check(3 "opening ${size}" "${p}" --board "${fab_fixture}/fab-pads.kicad_pcb")
    cp_fab_expect_reason("${report}" "openings" "opening_size" "U1 pin A1" "opening ${size} in ${name}")
  endforeach()
endforeach()

# A large round rectangle. In the last files, the middle of a straight side is
# 0.03 mm or 0.008 mm away from its place, or an arc has another middle.
file(COPY_FILE "${fab_board}" "${changed}")
cp_fab_change("${changed}" "\n\t(gr_text" "
\t(gr_rect
\t\t(start 40 0)
\t\t(end 240 200)
\t\t(radius 20)
\t\t(stroke\n\t\t\t(width 0.05)\n\t\t\t(type default)\n\t\t)\n\t\t(fill no)\n\t\t(layer \"Edge.Cuts\")
\t\t(uuid \"71000000-0000-4000-8001-000000000099\")
\t)
\t(gr_text")
foreach(change "0|20000000|pass" "30000|20000000|fail" "0|20050000|fail" "0|20000000|fail|8000"
    "0|20000000|fail|0|8000" "0|20000000|fail|0|0|8000")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 off)
  list(GET change 1 middle)
  list(GET change 2 state)
  list(APPEND change 0 0 0)
  list(GET change 3 right)
  list(GET change 4 lower)
  list(GET change 5 left)
  math(EXPR right "240000000 + ${right}")
  math(EXPR lower "200000000 + ${lower}")
  math(EXPR left "40000000 + ${left}")
  cp_fab_package("${p}")
  cp_fab_draw("${p}/fab-mini-Edge_Cuts.gm1" "X60000000Y0D02*\nX140000000Y${off}D01*\nX220000000Y0D01*
G75*\nG02*\nX240000000Y-20000000I0J-${middle}D01*\nG01*\nX${right}Y-100000000D01*\nX240000000Y-180000000D01*
G02*\nX220000000Y-200000000I-20000000J0D01*\nG01*\nX140000000Y-${lower}D01*\nX60000000Y-200000000D01*
G02*\nX40000000Y-180000000I0J20000000D01*\nG01*\nX${left}Y-100000000D01*\nX40000000Y-20000000D01*
G02*\nX60000000Y0I20000000J0D01*\nG01*\n")
  cp_fab_check(3 "round rectangle" "${p}" --board "${changed}")
  cp_fab_expect_state("${report}" "outline" "${state}" "round rectangle ${change}")
endforeach()

# A very large round corner and a very large curve. The straight lines that the
# check uses for them are farther away from them than the step of a small one.
file(COPY_FILE "${fab_board}" "${changed}")
set(style "\t\t(stroke\n\t\t\t(width 0.05)\n\t\t\t(type default)\n\t\t)\n\t\t(fill no)\n\t\t(layer \"Edge.Cuts\")")
cp_fab_change("${changed}" "\n\t(gr_text" "
\t(gr_rect\n\t\t(start 40 0)\n\t\t(end 860 820)\n\t\t(radius 400)
${style}\n\t\t(uuid \"71000000-0000-4000-8001-000000000098\")\n\t)
\t(gr_curve\n\t\t(pts\n\t\t\t(xy 100 100) (xy 200 220) (xy 300 220) (xy 400 100)\n\t\t)
${style}\n\t\t(uuid \"71000000-0000-4000-8001-000000000097\")\n\t)
\t(gr_text")
foreach(off 0 40000)
  set(text "X440000000Y0D02*\nX460000000Y0D01*
G75*\nG02*\nX860000000Y-400000000I0J-400000000D01*\nG01*\nX860000000Y-420000000D01*
G02*\nX460000000Y-820000000I-400000000J0D01*\nG01*\nX440000000Y-820000000D01*
G02*\nX40000000Y-420000000I0J400000000D01*\nG01*\nX40000000Y-400000000D01*
G02*\nX440000000Y0I400000000J0D01*\nG01*\nX100000000Y-100000000D02*\n")
  foreach(i RANGE 1 200)
    math(EXPR x "100000000 + 1500000 * ${i}")
    math(EXPR y "100000000 + 9000 * ${i} * (200 - ${i}) + ${off} * (${i} % 2)")
    string(APPEND text "X${x}Y-${y}D01*\n")
  endforeach()
  cp_fab_package("${p}")
  cp_fab_draw("${p}/fab-mini-Edge_Cuts.gm1" "${text}")
  cp_fab_check(3 "large curves" "${p}" --board "${changed}")
  if(off EQUAL 0)
    cp_fab_expect_state("${report}" "outline" "pass" "large curves")
  else()
    cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "large curves")
  endif()
endforeach()

# A point that is not at the end of a line, as a line without a length and as a
# flash. It is not a part of the board, and it does not change its size.
foreach(point "X60000000Y5000000D02*\nX60000000Y5000000D01*" "X60000000Y5000000D03*")
  cp_fab_package("${p}")
  cp_fab_draw("${p}/fab-mini-Edge_Cuts.gm1" "${point}\n")
  cp_fab_check(3 "point ${point}" "${p}" --board "${fab_board}")
  cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "point ${point}")
  cp_fab_expect_failure("${report}" "edge_clearance" "open_outline" "outline" "" "point ${point}")
  if(NOT "${report}" MATCHES "\"check\":\"board_length\",\"state\":\"pass\",\"examined\":1,\"failed\":0,\"least\":30,")
    message(FATAL_ERROR "The point changed the size of the board: ${report}")
  endif()
endforeach()
# A file that has only a point has no size.
cp_fab_package("${p}")
file(READ "${p}/fab-mini-Edge_Cuts.gm1" text)
string(REGEX REPLACE "D10[*]\n.*" "D10*\nX60000000Y5000000D03*\nM02*\n" text "${text}")
file(WRITE "${p}/fab-mini-Edge_Cuts.gm1" "${text}")
cp_fab_check(3 "only a point" "${p}" --board "${fab_board}")
foreach(check board_length board_width)
  cp_fab_expect_reason("${report}" "${check}" "open_outline" "outline" "only a point")
endforeach()

# KiCad writes the sides of a filled drawing as thin lines, and then its area. The
# lines have no width of their own. The area can start at another corner.
set(thin "%TA.AperFunction,EtchedComponent*%\n%ADD90C,0.010000*%\n%TD*%\nD90*\n")
set(lines "X50000000Y0D02*\nX52000000Y0D01*\nX52000000Y-2000000D01*\nX51000000Y-1000000D01*\nX50000000Y-2000000D01*\nX50000000Y0D01*\n")
set(area "G36*\nX52000000Y0D02*\nX52000000Y-2000000D01*\nX51000000Y-1000000D01*\nX50000000Y-2000000D01*\nX50000000Y0D01*\nX52000000Y0D01*\nG37*\n")
string(REPLACE "X51000000Y-1000000D01*\n" "" chord "${lines}")
string(REPLACE "X50000000Y0D01*\n" "" open "${lines}")
string(REPLACE "-1000000D01" "-1100000D01" outside "${lines}")
set(shorter "X50500000Y-500000D02*\nX51500000Y-500000D01*\nX50500000Y-500000D01*\n")
set(apart "X50000000Y0D02*\nX51000000Y-500000D01*\n${lines}")
string(REPLACE "\nX51000000Y-1000000D01*" "\n%ADD91C,0.020000*%\nD91*\nX51000000Y-1000000D01*" mixed "${lines}")
set(net "%TO.N,VCC*%\n${lines}%TD*%\n")
foreach(change "lines;area;pass" "shorter;area;pass" "chord;area;fail" "open;area;fail" "outside;area;fail"
    "apart;area;fail" "mixed;area;fail" "net;area;fail" "area;lines;fail" "lines;chord;fail")
  list(GET change 0 first)
  list(GET change 1 second)
  list(GET change 2 state)
  cp_fab_package("${p}")
  cp_fab_draw("${p}/fab-mini-F_Cu.gtl" "${thin}${${first}}${${second}}")
  cp_fab_check(3 "${first} and ${second}" "${p}")
  cp_fab_expect_state("${report}" "track_width" "${state}" "${first} and ${second}")
endforeach()

# A thin line of the legend is a failure also when its mask is not readable. The
# profile here has a limit and not only advice.
file(COPY_FILE "${fab_jlcpcb}" "${base}/profile.json")
cp_fab_change("${base}/profile.json" "\"id\": \"silk_line_width\",\n      \"recommended\"" "\"id\": \"silk_line_width\",\n      \"min\"")
foreach(mask complete clear missing)
  cp_fab_package("${p}")
  cp_fab_draw("${p}/fab-mini-F_Silkscreen.gto" "%ADD90C,0.050000*%\nD90*\nX3000000Y-3000000D02*\nX4000000Y-3000000D01*\n")
  if(mask STREQUAL "missing")
    file(REMOVE "${p}/fab-mini-F_Mask.gts")
  elseif(mask STREQUAL "clear")
    cp_fab_change("${p}/fab-mini-F_Mask.gts" "M02*" "%LPC*%\nD10*\nX3000000Y0D03*\nM02*")
  endif()
  cp_fab_run(3 "${mask} mask" check package "${p}" --profile "${base}/profile.json")
  cp_fab_expect_failure("${report}" "silk_line_width" "below_limit" "" "fab-mini-F_Silkscreen.gto" "${mask} mask")
endforeach()
message(STATUS "PASS installed_fab_shapes")
