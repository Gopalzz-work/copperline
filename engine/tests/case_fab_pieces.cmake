# Free pads with shapes that are apart or that only just overlap, and with arcs whose mid point
# is not in the middle. The real KiCad 10.0.9 made the files, and installed_fab_limits_kicad
# proves that they are still what KiCad makes.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_random.cmake")
cp_fab_begin("fab-pieces")
set(board "${fab_fixture}/fab-pieces.kicad_pcb")
set(changed "${base}/changed.kicad_pcb")
set(p "${base}/package")
set(areas "${base}/areas")
foreach(path "${p}" "${areas}")
  cp_make_empty("${path}")
  file(COPY "${fab_fixture}/pieces/" DESTINATION "${path}")
  cp_fab_random_documents("${path}")
endforeach()
file(COPY_FILE "${fab_fixture}/pieces-areas-F_Cu.gtl" "${areas}/fab-pieces-F_Cu.gtl")

# Check the package with a board that has another text.
function(cp_fab_other label old new)
  file(COPY_FILE "${board}" "${changed}")
  cp_fab_change("${changed}" "${old}" "${new}")
  cp_fab_check(3 "${label}" "${p}" --board "${changed}")
  set(report "${report}" PARENT_SCOPE)
endfunction()
function(cp_fab_unknown label pin old new)
  cp_fab_other("${label}" "${old}" "${new}")
  cp_fab_expect_reason("${report}" "copper" "copper_shape" "U1 pin ${pin}" "${label}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "U1 pin ${pin}" "${label}")
  cp_fab_expect_no_difference("${report}" "${label}")
endfunction()
function(cp_fab_wrong label pin old new)
  cp_fab_other("${label}" "${old}" "${new}")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "U1 pin ${pin}" "" "${label}")
  cp_fab_state("${report}" "openings" state)
  if("${state}" STREQUAL "pass")
    message(FATAL_ERROR "${label}: the openings have another shape")
  endif()
endfunction()
function(cp_fab_equal label old new)
  cp_fab_other("${label}" "${old}" "${new}")
  cp_fab_expect_state("${report}" "copper" "pass" "${label}")
  cp_fab_expect_state("${report}" "openings" "pass" "${label}")
endfunction()

# The files are correct for the board, also when they have the same pads as areas.
cp_fab_check(3 "areas" "${areas}" --board "${board}")
cp_fab_expect_state("${report}" "copper" "pass" "areas")
cp_fab_expect_no_difference("${report}" "areas")
cp_fab_check(3 "pieces" "${p}" --board "${board}")
foreach(check layers export connections copper outline openings placement)
  cp_fab_expect_state("${report}" "${check}" "pass" "pieces")
endforeach()
cp_fab_expect_no_difference("${report}" "pieces")

# The two lines of U1.1 overlap by 0.004 mm. With a gap of 0.001 mm the pad has two pieces. Each
# place of the seam is nearer to the edge than the tolerance, so only the pieces show it.
set(line "(gr_line (start -1.5 0.496) (end 1.5 0.496)")
foreach(y 0.5005 0.501)
  cp_fab_other("seam at ${y}" "${line}" "(gr_line (start -1.5 ${y}) (end 1.5 ${y})")
  cp_fab_expect_failure("${report}" "copper" "pad_differs" "U1 pin 1" "" "seam at ${y}")
  cp_fab_expect_reason("${report}" "openings" "opening_size" "U1 pin 1" "seam at ${y}")
endforeach()
# The two lines of U1.2 cross with an angle of 0.01 rad. When one of them moves by 0.002 mm, the
# slit between them becomes shorter by 0.2 mm.
set(line "(gr_line (start -1.5 0.49) (end 1.5 0.52)")
cp_fab_unknown("slit" 2 "${line}" "(gr_line (start -1.5 0.488) (end 1.5 0.518)")

# U1.3 has two shapes that are apart, and one of them alone is so near to the pad that it gives
# no result. The pad U1.4 of another net is at the same middle.
set(dot "(start 1.5438 0.1327) (end 1.5438 0.1327)")
foreach(package "${p}" "${areas}")
  foreach(new "(start 1.5438 0.1627) (end 1.5438 0.1627)" "(start 1.5738 0.1327) (end 1.5738 0.1327)")
    file(COPY_FILE "${board}" "${changed}")
    cp_fab_change("${changed}" "${dot}" "${new}")
    cp_fab_check(3 "moved shape" "${package}" --board "${changed}")
    cp_fab_expect_found("${report}" "moved shape" copper)
  endforeach()
endforeach()
file(READ "${p}/fab-pieces-F_Cu.gtl" text)
if(NOT "${text}" MATCHES "%TO.N,N3[*]%\nX[0-9]+Y-[0-9]+D03[*]\n(D[0-9]+[*]\n)(X[0-9]+Y-[0-9]+D03[*]\n)")
  message(FATAL_ERROR "U1.3 has not two flashes: ${text}")
endif()
set(flash "${CMAKE_MATCH_1}${CMAKE_MATCH_2}")
cp_fab_change("${p}/fab-pieces-F_Cu.gtl" "${flash}" "")
cp_fab_check(3 "missing shape" "${p}" --board "${board}")
cp_fab_state("${report}" "copper" state)
if("${state}" STREQUAL "pass")
  message(FATAL_ERROR "A shape of U1.3 is missing: ${report}")
endif()
# One of the two flashes has the name of another net.
cp_fab_draw("${p}/fab-pieces-F_Cu.gtl" "%TO.N,N5*%\n${flash}")
cp_fab_check(3 "other net" "${p}" --board "${board}")
cp_fab_expect_found("${report}" "other net" copper)
file(COPY_FILE "${fab_fixture}/pieces/fab-pieces-F_Cu.gtl" "${p}/fab-pieces-F_Cu.gtl")

# Files without the names of the nets. The board says nothing about the pad U1.4 then, but no
# copper is too much.
file(READ "${p}/fab-pieces-F_Cu.gtl" text)
string(REGEX REPLACE "%T[OD][^\n]*\n" "" text "${text}")
file(WRITE "${p}/fab-pieces-F_Cu.gtl" "${text}")
cp_fab_check(3 "no names" "${p}" --board "${board}")
cp_fab_expect_reason("${report}" "copper" "missing_input" "names of the nets in the copper files" "no names")
cp_fab_expect_no_difference("${report}" "no names")
file(COPY_FILE "${fab_fixture}/pieces/fab-pieces-F_Cu.gtl" "${p}/fab-pieces-F_Cu.gtl")

# KiCad draws the arc of U1.5 only from its ends and from the distance of the mid point to the
# line between them. The middle of the circle through the three points gives another arc.
set(arc "(mid -2.043422 -1.035071)")
cp_fab_equal("mid point in the middle" "${arc}" "(mid -2.356529 -1.390562)")
cp_fab_wrong("middle of the circle" 5 "${arc}" "(mid -2.399441 -1.352765)")
cp_fab_wrong("other height" 5 "${arc}" "(mid -2.371537 -1.377342)")
# The mid point of U1.6 is far from the middle, and KiCad draws the other part of the circle.
set(arc "(mid -0.615997 -0.645007)")
cp_fab_equal("other part" "${arc}" "(mid -1.052854 -0.447469)")
cp_fab_wrong("part with the mid point" 6 "${arc}" "(mid -0.348542 -0.053528)")
# The arc of U1.7 ends at its start. KiCad draws only a dot there and no circle.
set(arc "(gr_arc (start -1.5 0.5) (mid 0.5 0.5) (end -1.5 0.5) (width 0.3))")
cp_fab_equal("dot" "${arc}" "(gr_line (start -1.5 0.5) (end -1.5 0.5) (width 0.3))")
cp_fab_wrong("circle" 7 "${arc}" "(gr_circle (center -0.5 0.5) (end 0.5 0.5) (width 0.3))")
message(STATUS "PASS installed_fab_pieces")
