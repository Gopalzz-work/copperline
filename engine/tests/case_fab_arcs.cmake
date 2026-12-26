# Pads with cut and round corners at each angle, filled drawings with arcs in
# their edge, and arcs that are almost straight, as KiCad writes them.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-arcs")
set(p "${base}/package")
set(board "${fab_fixture}/fab-arcs.kicad_pcb")
set(changed "${base}/changed.kicad_pcb")
function(cp_fab_arcs)
  cp_make_empty("${p}")
  file(COPY "${fab_fixture}/arcs/" DESTINATION "${p}")
endfunction()

# The only failures are the drawings that this package does not have. KiCad wrote
# two arcs with a large radius and one with a small angle as straight lines.
cp_fab_arcs()
cp_fab_check(3 "arc board" "${p}" --board "${board}")
foreach(check layers export connections outline openings placement bom board_length board_width
    track_width silk_line_width clearance edge_clearance silk_clearance)
  cp_fab_expect_state("${report}" "${check}" "pass" "arc board")
endforeach()
cp_json_assert_eq("${report}" "3" "arc board" "failures_total")
# The drawings on the bottom copper have no comparison. The other copper has one.
cp_fab_expect_reason("${report}" "copper" "copper_graphics" "fab-arcs-B_Cu.gbl" "arc board")

# An opening with another shape or angle, at pads with cut and round corners.
foreach(change
    "10FreePoly0,10.000000|10RotRect,2.500000X1.700000X10.000000|R1"
    "10FreePoly0,10.000000|10FreePoly0,14.000000|R1"
    "10FreePoly0,10.000000|10FreePoly0,190.000000|R1"
    "11FreePoly1,45.000000|11RotRect,2.500000X1.700000X45.000000|R2"
    "12FreePoly2,30.000000|12FreePoly1,30.000000|R3"
    "13FreePoly3,200.000000|13FreePoly0,200.000000|R4"
    "14FreePoly4,73.500000|14FreePoly4,163.500000|R5"
    "15FreePoly5,90.000000|15RotRect,2.560000X1.700000X90.000000|R6")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  list(GET change 2 part)
  cp_fab_arcs()
  cp_fab_change("${p}/fab-arcs-F_Mask.gts" "%ADD${old}*%"
    "%AMRotRect*\n21,1,$1,$2,0,0,$3*%\n%ADD${new}*%")
  cp_fab_check(3 "opening ${new}" "${p}" --board "${board}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "${part} pin 1" "opening ${new}")
endforeach()

# The box of the opening has the margin of the board on each side, also for a
# paste opening that is smaller than its pad.
foreach(change "mask|0.05|0.035" "mask|0.05|0.065" "paste|-0.05|-0.03" "paste|-0.05|-0.065")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 kind)
  list(GET change 1 old)
  list(GET change 2 new)
  cp_fab_arcs()
  file(READ "${board}" text)
  string(REPLACE "(solder_${kind}_margin ${old})" "(solder_${kind}_margin ${new})" text "${text}")
  file(WRITE "${changed}" "${text}")
  cp_fab_check(3 "${kind} margin ${new}" "${p}" --board "${changed}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "R1 pin 1" "${kind} margin ${new}")
endforeach()

# A straight line is the copper of an arc only when it is near the arc: a higher
# arc, an arc with a smaller radius, and another end or width.
foreach(change
    "(mid 10 16.0144)|(mid 10 16.06)"
    "(mid 10 16.0144)|(mid 10 16.02)"
    "(mid 10 16.0144)|(mid 17 16.0144)"
    "(end 16 16)|(end 16 16.0001)"
    "(end 16 16)\n\t\t(width 0.2)|(end 16 16)\n\t\t(width 0.21)")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 old)
  list(GET change 1 new)
  cp_fab_arcs()
  file(COPY_FILE "${board}" "${changed}")
  cp_fab_change("${changed}" "${old}" "${new}")
  cp_fab_check(3 "arc ${new}" "${p}" --board "${changed}")
  cp_fab_expect_failure("${report}" "copper" "track_missing" "T1" "fab-arcs-F_Cu.gtl" "arc ${new}")
endforeach()
# KiCad draws an arc of a track as a line when its radius is half of the largest number of
# KiCad (1.0737 m) or more, or when its angle is less than 0.1 degrees. These arcs have a
# radius of 1.0834 m and 1.0563 m.
foreach(change "17 16.078|0" "17 16.08|1")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 mid)
  list(GET change 1 failures)
  cp_fab_arcs()
  file(COPY_FILE "${board}" "${changed}")
  cp_fab_change("${changed}" "(mid 10 16.0144)\n\t\t(end 16 16)" "(mid ${mid})\n\t\t(end 30 16)")
  cp_fab_change("${p}/fab-arcs-F_Cu.gtl" "X16000000Y-16000000D01*" "X30000000Y-16000000D01*")
  cp_fab_check(3 "long arc ${mid}" "${p}" --board "${changed}")
  if(failures)
    cp_fab_expect_failure("${report}" "copper" "track_missing" "T1" "" "long arc ${mid}")
  else()
    cp_fab_expect_state("${report}" "copper" "not_checked" "long arc ${mid}")
  endif()
endforeach()
foreach(change "22.00019|0" "22.0012|1")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 mid)
  list(GET change 1 failures)
  cp_fab_arcs()
  file(COPY_FILE "${board}" "${changed}")
  cp_fab_change("${changed}" "(mid 4.45 22.0001)" "(mid 4.45 ${mid})")
  cp_fab_check(3 "short arc ${mid}" "${p}" --board "${changed}")
  if(failures)
    cp_fab_expect_failure("${report}" "copper" "track_missing" "T3" "" "short arc ${mid}")
  else()
    cp_fab_expect_state("${report}" "copper" "not_checked" "short arc ${mid}")
  endif()
endforeach()
# A line in place of an arc that is not almost straight.
cp_fab_arcs()
file(READ "${p}/fab-arcs-F_Cu.gtl" text)
string(REGEX REPLACE "(X4000000Y-25000000D02[*]\n)G75[*]\nG0[23][*]\n(X14000000Y-25000000)I[-0-9]+J[-0-9]+D01[*]" "\\1\\2D01*" line "${text}")
if("${line}" STREQUAL "${text}")
  message(FATAL_ERROR "The arc of T4 is not in the file")
endif()
file(WRITE "${p}/fab-arcs-F_Cu.gtl" "${line}")
cp_fab_check(3 "line for an arc" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "copper" "track_missing" "T4" "fab-arcs-F_Cu.gtl" "line for an arc")

# A thin arc or line that is not at the edge of an area has a width. An area can
# have more than one part, and each part of the edge is at one of them.
set(thin "%TA.AperFunction,EtchedComponent*%\n%ADD90C,0.010000*%\n%TD*%\nD90*\n")
set(arc "X30000000Y-36000000D02*\nG75*\nG03*\nX34000000Y-36000000I2000000J0D01*\nG01*\n")
set(chord "X30000000Y-36000000D01*\n")
set(bow "X30000000Y-36000000D02*\nX34000000Y-39000000D01*\nX34000000Y-36000000D01*\nX30000000Y-39000000D01*\nX30000000Y-36000000D01*\n")
set(left "G36*\nX30000000Y-36000000D02*\nX32000000Y-37500000D01*\nX30000000Y-39000000D01*\nX30000000Y-36000000D01*\nG37*\n")
set(right "G36*\nX34000000Y-36000000D02*\nX32000000Y-37500000D01*\nX34000000Y-39000000D01*\nX34000000Y-36000000D01*\nG37*\n")
set(half "G36*\nX30000000Y-36000000D02*\nG75*\nG03*\nX34000000Y-36000000I2000000J0D01*\nG01*\nX30000000Y-36000000D01*\nG37*\n")
set(flat "G36*\nX30000000Y-36000000D02*\nX32000000Y-38000000D01*\nX34000000Y-36000000D01*\nX30000000Y-36000000D01*\nG37*\n")
# KiCad can calculate the arc of an area again. Its middle is then 0.003 mm away.
string(REPLACE "I2000000J0D" "I2000000J3000D" near "${half}")
string(REPLACE "I2000000J0D" "I2000000J30000D" far "${half}")
set(other "%TO.N,T1*%\n${right}%TD*%\n")
foreach(change "arc|chord|near|pass" "arc|chord|far|fail" "bow|left|other|fail" "arc|chord|half|pass" "arc|chord|flat|fail" "arc|chord||fail" "bow|left|right|pass"
    "bow|left||fail" "bow|right||fail" "arc|left|right|fail")
  string(REPLACE "|" ";" change "${change}")
  set(text "${thin}")
  foreach(i 0 1 2)
    list(GET change ${i} name)
    if(NOT name STREQUAL "")
      string(APPEND text "${${name}}")
    endif()
  endforeach()
  list(GET change 3 state)
  cp_fab_arcs()
  cp_fab_draw("${p}/fab-arcs-B_Cu.gbl" "${text}")
  cp_fab_check(3 "${change}" "${p}" --board "${board}")
  cp_fab_expect_state("${report}" "track_width" "${state}" "${change}")
endforeach()

# KiCad writes a filled circle as two half arcs. Their width is half of the
# diameter of the circle. A ring and a half arc have only the width of their line.
# The profile here has a limit for the legend and not only advice.
file(COPY_FILE "${fab_jlcpcb}" "${base}/profile.json")
cp_fab_change("${base}/profile.json" "\"id\": \"silk_line_width\",\n      \"recommended\"" "\"id\": \"silk_line_width\",\n      \"min\"")
function(cp_fab_halves out width radius)
  math(EXPR right "32000000 + ${radius}")
  math(EXPR left "32000000 - ${radius}")
  set(${out}_first "%ADD90C,${width}*%\nD90*\nX${right}Y-38000000D02*\nG75*\nG02*\nX${left}Y-38000000I-${radius}J0D01*\nG01*\n" PARENT_SCOPE)
  set(${out}_second "X${left}Y-38000000D02*\nG75*\nG02*\nX${right}Y-38000000I${radius}J0D01*\nG01*\n" PARENT_SCOPE)
  set(${out}_again "X${left}Y-38000000D02*\nG75*\nG03*\nX${right}Y-38000000I${radius}J0D01*\nG01*\n" PARENT_SCOPE)
  set(${out}_large "X${left}Y-38000000D02*\nG75*\nG02*\nX${right}Y-38000000I${radius}J400000D01*\nG01*\n" PARENT_SCOPE)
  math(EXPR top "38000000 - ${radius}")
  set(${out}_quarter "X32000000Y-${top}D02*\nG75*\nG02*\nX${right}Y-38000000I0J-${radius}D01*\nG01*\n" PARENT_SCOPE)
  set(${out}_oval "X${left}Y-38000000D02*\nX${right}Y-38000000D01*\n" PARENT_SCOPE)
endfunction()
foreach(change "track_width|B_Cu.gbl|0.090000|45000|second|0.18" "track_width|B_Cu.gbl|0.045000|22500|second|0.09|0.1"
    "track_width|B_Cu.gbl|0.090000|45100|second|0.09|0.1" "track_width|B_Cu.gbl|0.090000|45000||0.09|0.1"
    "track_width|B_Cu.gbl|0.090000|45000|again|0.09|0.1" "track_width|B_Cu.gbl|0.090000|45000|oval|0.09|0.1"
    "track_width|B_Cu.gbl|0.090000|45000|large|0.09|0.1" "track_width|B_Cu.gbl|0.090000|45000|quarter|0.09|0.1"
    "silk_line_width|F_Silkscreen.gto|0.100000|50000|second|0.2"
    "silk_line_width|F_Silkscreen.gto|0.070000|35000|second|0.14|0.15"
    "silk_line_width|F_Silkscreen.gto|0.100000|400000|second|0.1|0.15")
  string(REPLACE "|" ";" change "${change}")
  list(GET change 0 check)
  list(GET change 1 name)
  list(GET change 2 width)
  list(GET change 3 radius)
  list(GET change 4 other)
  list(GET change 5 measured)
  list(LENGTH change length)
  cp_fab_halves(halves "${width}" "${radius}")
  cp_fab_arcs()
  cp_fab_draw("${p}/fab-arcs-${name}" "${halves_first}${halves_${other}}")
  cp_fab_run(3 "circle ${change}" check package "${p}" --board "${board}" --profile "${base}/profile.json")
  if(length EQUAL 7)
    list(GET change 6 limit)
    cp_fab_expect_failure("${report}" "${check}" "below_limit" "" "fab-arcs-${name}" "circle ${change}")
    cp_fab_expect_text("${report}" "\"measured\":${measured},\"limit\":${limit}" "circle ${change}")
  else()
    cp_fab_expect_state("${report}" "${check}" "pass" "circle ${change}")
    if(NOT "${report}" MATCHES "\"check\":\"${check}\",\"state\":\"pass\",\"examined\":[0-9]+,\"failed\":0,\"least\":${measured},")
      message(FATAL_ERROR "circle ${change}: the least width is not ${measured}: ${report}")
    endif()
  endif()
endforeach()
message(STATUS "PASS installed_fab_arcs")
