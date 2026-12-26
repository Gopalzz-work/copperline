# Files with forms that KiCad does not write. The check never passes such a file: the reader
# refuses it, or the check has no result, or it finds the difference.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-forms")
set(p "${base}/package")
set(other_place "The file has a command at a place where KiCad does not write it.")

# A fresh copy of an exported package, without its record.
macro(cp_fab_copy name)
  cp_make_empty("${p}")
  file(COPY "${fab_fixture}/${name}/" DESTINATION "${p}")
  file(REMOVE "${p}/copperline-package.json")
  set(board "${fab_fixture}/fab-${name}.kicad_pcb")
endmacro()

# The reader refuses the file, so its checks have no result.
function(cp_fab_expect_refused label file check text)
  cp_fab_check(3 "${label}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "files" "unreadable_file" "${file}" "" "${label}")
  cp_fab_expect_text("${report}" "${text}" "${label}")
  cp_fab_expect_state("${report}" "${check}" "not_checked" "${label}")
endfunction()

# The outline is only lines and arcs with the width of the board. This area goes along the round
# corner and the left side, and its last side goes across the board.
set(edge "${p}/fab-mini-Edge_Cuts.gm1")
cp_fab_copy(mini)
cp_fab_draw("${edge}" "G36*
X1000000Y0D02*
G75*
G03*
X0Y-1000000I0J-1000000D01*
G01*
X0Y-8000000D01*
X1000000Y0D01*
G37*
")
cp_fab_check(3 "area in the outline" "${p}" --board "${board}")
cp_fab_expect_reason("${report}" "outline" "outline_form" "fab-mini-Edge_Cuts.gm1" "area in the outline")
cp_fab_copy(mini)
cp_fab_change("${edge}" "G04 APERTURE END" "%ADD11C,5.000000*%\nG04 APERTURE END")
cp_fab_draw("${edge}" "D11*\nX29000000Y0D03*\n")
cp_fab_check(3 "flash in the outline" "${p}" --board "${board}")
cp_fab_expect_reason("${report}" "outline" "outline_form" "fab-mini-Edge_Cuts.gm1" "flash in the outline")
cp_fab_copy(mini)
cp_fab_change("${edge}" "G04 APERTURE END" "%ADD11C,3.000000*%\nG04 APERTURE END")
cp_fab_change("${edge}" "X1000000Y0D02*\nX29000000Y0D01*" "D11*\nX1000000Y0D02*\nX29000000Y0D01*\nD10*")
cp_fab_check(3 "wide line in the outline" "${p}" --board "${board}")
cp_fab_expect_failure("${report}" "outline" "outline_extra" "" "" "wide line in the outline")
cp_fab_expect_failure("${report}" "outline" "outline_missing" "" "" "wide line in the outline")

# A length in micrometres as KiCad writes it.
function(cp_fab_mm value out_var)
  set(sign "")
  if(value LESS 0)
    set(sign "-")
    math(EXPR value "-(${value})")
  endif()
  math(EXPR whole "${value}/1000")
  math(EXPR part "${value}%1000+1000")
  string(SUBSTRING "${part}" 1 3 part)
  set(${out_var} "${sign}${whole}.${part}000" PARENT_SCOPE)
endfunction()

# The corners of a rectangle, as "count,x,y,x,y...". The first side has more points on it.
function(cp_fab_corners out_var more x0 y0 x1 y1 x2 y2 x3 y3)
  math(EXPR count "4+${more}")
  set(text "${count}")
  foreach(i RANGE ${more})
    math(EXPR x "${x0}+(${x1}-(${x0}))*${i}/(${more}+1)")
    math(EXPR y "${y0}+(${y1}-(${y0}))*${i}/(${more}+1)")
    cp_fab_mm(${x} x)
    cp_fab_mm(${y} y)
    string(APPEND text ",${x},${y}")
  endforeach()
  foreach(point "${x1};${y1}" "${x2};${y2}" "${x3};${y3}" "${x0};${y0}")
    list(GET point 0 x)
    list(GET point 1 y)
    cp_fab_mm(${x} x)
    cp_fab_mm(${y} y)
    string(APPEND text ",${x},${y}")
  endforeach()
  set(${out_var} "${text}" PARENT_SCOPE)
endfunction()

# Replace the rectangle of U1 pin 57 with four pieces that cover each other around a window.
# With more = 0 and with more = 32, the window is between the points that a check with samples
# looks at. The four pieces are one macro, or four free shapes at one place.
foreach(window "0;-760;10;175" "32;-60;360;350")
  list(GET window 0 more)
  list(GET window 1 x)
  list(GET window 2 y)
  list(GET window 3 half)
  math(EXPR left "${x}-${half}")
  math(EXPR right "${x}+${half}")
  math(EXPR bottom "${y}-${half}")
  math(EXPR top "${y}+${half}")
  cp_fab_corners(piece0 ${more} -1500 -1500 ${left} -1500 ${left} 1500 -1500 1500)
  cp_fab_corners(piece1 ${more} ${right} -1500 1500 -1500 1500 1500 ${right} 1500)
  cp_fab_corners(piece2 ${more} -1500 -1500 1500 -1500 1500 ${bottom} -1500 ${bottom})
  cp_fab_corners(piece3 ${more} 1500 1500 -1500 1500 -1500 ${top} 1500 ${top})
  foreach(layer "F_Cu.gtl;copper" "F_Mask.gts;openings" "F_Paste.gtp;openings")
    list(GET layer 0 file)
    list(GET layer 1 check)
    set(label "window with ${more} more points in ${file}")
    cp_fab_copy(pins)
    cp_fab_change("${p}/fab-pins-${file}" "%ADD11R,3.000000X3.000000*%" "%ADD11Window*%")
    cp_fab_change("${p}/fab-pins-${file}" "G04 APERTURE LIST*\n"
      "G04 APERTURE LIST*\n%AMWindow*\n4,1,${piece0},0*\n4,1,${piece1},0*\n4,1,${piece2},0*\n4,1,${piece3},0*%\n")
    cp_fab_expect_refused("one macro, ${label}" "fab-pins-${file}" "${check}"
      "An aperture macro is not one of the macros that KiCad writes.")

    cp_fab_copy(pins)
    set(macros "")
    set(apertures "")
    set(flashes "")
    foreach(i RANGE 3)
      string(APPEND macros "%AMFreePoly90${i}*\n4,1,${piece${i}},$1*%\n")
      string(APPEND apertures "%ADD9${i}FreePoly90${i},0.000000*%\n")
      string(APPEND flashes "D9${i}*\nX12000000Y-12000000D03*\n")
    endforeach()
    cp_fab_change("${p}/fab-pins-${file}" "G04 APERTURE LIST*\n" "G04 APERTURE LIST*\n${macros}")
    cp_fab_change("${p}/fab-pins-${file}" "G04 APERTURE END" "${apertures}G04 APERTURE END")
    cp_fab_change("${p}/fab-pins-${file}" "X12000000Y-12000000D03*\n" "${flashes}")
    cp_fab_check(3 "four shapes, ${label}" "${p}" --board "${board}")
    # In copper, other shapes of the net can fill the window, so there the check has no result.
    set(expected "fail")
    if("${check}" STREQUAL "copper")
      set(expected "not_checked")
    endif()
    cp_fab_expect_state("${report}" "${check}" "${expected}" "four shapes, ${label}")
  endforeach()
endforeach()

# An aperture in an area. A reader that puts the next points in the aperture loses them. The
# contour then ends at the first point of the aperture, which is 0 0.
foreach(name margins round)
  cp_fab_copy(${name})
  file(READ "${p}/fab-${name}-F_Cu.gtl" text)
  string(FIND "${text}" "G37*" end)
  string(SUBSTRING "${text}" 0 ${end} before)
  string(SUBSTRING "${text}" ${end} -1 after)
  string(FIND "${before}" "X" last REVERSE)
  string(SUBSTRING "${before}" 0 ${last} before)
  string(CONCAT text "${before}" "%ADD99C,1.000000*%\nX15000000Y-10000000D01*\nX12000000Y-13000000D01*\nX0Y0D01*\n"
    "${after}")
  file(WRITE "${p}/fab-${name}-F_Cu.gtl" "${text}")
  cp_fab_expect_refused("aperture in an area of ${name}" "fab-${name}-F_Cu.gtl" "copper" "${other_place}")
endforeach()

# KiCad writes only numbers in a macro of a free pad, and no calculation.
cp_fab_copy(margins)
file(READ "${p}/fab-margins-F_Cu.gtl" text)
string(FIND "${text}" "%AMFreePoly0*" start)
string(FIND "${text}" "G04 Aperture macros list end*" end)
math(EXPR length "${end}-${start}")
string(SUBSTRING "${text}" 0 ${start} before)
string(SUBSTRING "${text}" ${start} ${length} macros)
string(SUBSTRING "${text}" ${end} -1 after)
string(REPLACE ",-" ",2x-" macros "${macros}")
file(WRITE "${p}/fab-margins-F_Cu.gtl" "${before}${macros}${after}")
cp_fab_expect_refused("calculation in a macro" "fab-margins-F_Cu.gtl" "copper"
  "An aperture macro is not one of the macros that KiCad writes.")

# The kind of a hole is the one of the board.
foreach(change "ComponentDrill;ViaDrill" "ViaDrill;ComponentDrill")
  list(GET change 0 old)
  list(GET change 1 new)
  cp_fab_copy(mini)
  cp_fab_change("${p}/fab-mini-PTH.drl" "PTH,${old}" "PTH,${new}")
  cp_fab_check(3 "hole with ${new}" "${p}" --board "${board}")
  cp_fab_expect_failure("${report}" "drill" "hole_missing" "" "board" "hole with ${new}")
  cp_fab_expect_failure("${report}" "drill" "hole_extra" "hole" "board" "hole with ${new}")
endforeach()

# Two parts with one reference. The contacts in the hole H1 can then be between two parts.
cp_fab_copy(pins)
cp_fab_check(3 "one H1" "${p}" --board "${board}")
cp_fab_expect_state("${report}" "connections" "pass" "one H1")
file(COPY_FILE "${board}" "${base}/double.kicad_pcb")
cp_fab_change("${base}/double.kicad_pcb" "\"Reference\" \"H2\"" "\"Reference\" \"H1\"")
foreach(file F_Cu.gtl B_Cu.gbl)
  cp_fab_change("${p}/fab-pins-${file}" "%TO.P,H2,1*%" "%TO.P,H1,1*%")
endforeach()
foreach(file F_Mask.gts B_Mask.gbs)
  cp_fab_change("${p}/fab-pins-${file}" "%TO.C,H2*%" "%TO.C,H1*%")
endforeach()
cp_fab_change("${p}/fab-pins.d356" " H2 " " H1 ")
cp_fab_check(3 "two parts H1" "${p}" --board "${base}/double.kicad_pcb")
cp_fab_expect_reason("${report}" "connections" "missing_input" "one part for each reference on the board" "two parts H1")
message(STATUS "PASS installed_fab_forms")
