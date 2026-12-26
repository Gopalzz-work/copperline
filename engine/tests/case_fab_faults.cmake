# Copper, holes and legends that break a limit in a way that a simple search
# does not see, and files with very many objects at one place.
cmake_policy(VERSION 3.22)
cmake_policy(SET CMP0054 NEW)
include("${SCRIPTS}/fab_helpers.cmake")
cp_fab_begin("fab-faults")
set(p "${base}/package")
set(limits "${fab_fixture}/profile-no-tolerance.json")
function(cp_fab_limits label)
  cp_fab_run(3 "${label}" check package "${p}" --profile "${limits}" ${ARGN})
  set(report "${report}" PARENT_SCOPE)
endfunction()
function(cp_fab_all_files old new)
  file(GLOB files "${p}/*Cu.g*")
  foreach(path IN LISTS files)
    file(READ "${path}" text)
    string(REPLACE "${old}" "${new}" text "${text}")
    file(WRITE "${path}" "${text}")
  endforeach()
endfunction()

# Two nets of a net tie, near each other but away from the tie.
cp_make_empty("${p}")
file(COPY "${fab_fixture}/round/" DESTINATION "${p}")
string(CONCAT text "D16*\n%TO.N,AGND*%\nX12500000Y7000000D02*\nX12500000Y8000000D01*\n"
  "X8000000Y8000000D01*\nX8000000Y7270000D01*\nX6000000Y7270000D01*\n")
cp_fab_draw("${p}/fab-round-F_Cu.gtl" "${text}")
cp_fab_check(3 "net tie" "${p}" --board "${fab_fixture}/fab-round.kicad_pcb")
cp_fab_expect_failure("${report}" "clearance" "below_limit" "" "" "net tie")

# A net that the net tie does not have is a short circuit on its drawing, one
# time for each net, in each order of the objects.
foreach(place "M02*" "G04 APERTURE END LIST*\n")
  cp_make_empty("${p}")
  file(COPY "${fab_fixture}/round/" DESTINATION "${p}")
  string(CONCAT text "D16*\n%TO.N,OTHER*%\nX12000000Y7000000D02*\nX12000000Y9000000D01*\n"
    "X12000000Y6000000D01*\n%TD*%\n")
  if(place STREQUAL "M02*")
    set(text "${text}M02*")
  else()
    set(text "${place}${text}")
  endif()
  cp_fab_change("${p}/fab-round-F_Cu.gtl" "${place}" "${text}")
  cp_fab_check(3 "net on a net tie" "${p}" --board "${fab_fixture}/fab-round.kicad_pcb")
  cp_fab_expect_failure("${report}" "connections" "short_circuit" "NT1" "OTHER" "net on a net tie")
  string(REGEX MATCHALL "\"object\":\"NT1\",\"other\":\"OTHER\"" found "${report}")
  list(LENGTH found count)
  cp_assert_eq("${count}" "1" "one finding for one net")
endforeach()

# Without a complete drill file, no check of the holes has a result.
foreach(name PTH NPTH none)
  cp_fab_package("${p}")
  if(name STREQUAL "none")
    file(REMOVE "${p}/fab-mini-PTH.drl" "${p}/fab-mini-NPTH.drl")
  else()
    cp_fab_change("${p}/fab-mini-${name}.drl" "G05\nT1" "G05\nG91\nT1")
  endif()
  cp_fab_limits("no ${name}")
  foreach(check hole_clearance via_hole_clearance npth_hole_clearance inner_hole_clearance
      inner_via_hole_clearance hole_to_hole via_hole_to_hole annular_width via_annular_width
      hole_size npth_hole_size slot_width npth_slot_width)
    cp_fab_state("${report}" "${check}" state)
    if(NOT state STREQUAL "not_checked")
      message(FATAL_ERROR "${check} is ${state} with the bad file ${name}: ${report}")
    endif()
  endforeach()
endforeach()

# An additional drill file that cannot be read can have more holes.
cp_fab_package("${p}")
file(READ "${p}/fab-mini-NPTH.drl" text)
string(REPLACE "G05\nT1" "G05\nG91\nT1" text "${text}")
file(WRITE "${p}/more.drl" "${text}")
foreach(arguments "" "--board;${fab_board}")
  cp_fab_limits("bad drill file" ${arguments})
  cp_fab_expect_state("${report}" "drill" "not_checked" "bad drill file")
endforeach()

# The function of a drill file is its first and its last layer.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-NPTH.drl" "NonPlated,1,4" "NonPlated,1,2")
cp_fab_limits("drill span")
cp_fab_expect_failure("${report}" "layers" "layer_order" "fab-mini-NPTH.drl" "" "drill span")

# Via holes without a via pad in the Gerber files.
cp_fab_package("${p}")
cp_fab_all_files("AperFunction,ViaPad" "AperFunction,Other")
cp_fab_limits("no via pads")
cp_fab_expect_reason("${report}" "via_diameter" "nothing_examined" "via pads" "no via pads")

# A hole without plating in the pad of a net.
cp_fab_package("${p}")
cp_fab_change("${p}/fab-mini-NPTH.drl" "T1C2.200" "T1C0.600")
cp_fab_change("${p}/fab-mini-NPTH.drl" "X3.5Y-3.5" "X16.0Y-14.0")
cp_fab_change("${p}/fab-mini.d356" "D0866UA00X+001378Y-001378" "D0236UA00X+006299Y-005512")
cp_fab_limits("hole in a pad")
cp_fab_expect_failure("${report}" "npth_hole_clearance" "below_limit" "" "" "hole in a pad")
string(JSON count LENGTH "${report}" "failures")
math(EXPR last "${count}-1")
set(found FALSE)
foreach(i RANGE ${last})
  string(JSON item GET "${report}" "failures" ${i})
  string(JSON name GET "${item}" "check")
  if(name STREQUAL "npth_hole_clearance")
    string(JSON measured GET "${item}" "measured")
    string(JSON other GET "${item}" "other")
    # The pad has a radius of 0.75 mm and the hole one of 0.3 mm.
    if("${measured};${other}" STREQUAL "-1.05;SIG")
      set(found TRUE)
    endif()
  endif()
endforeach()
if(NOT found)
  message(FATAL_ERROR "The clearance of the hole in the pad is not -1.05: ${report}")
endif()

# A legend that covers an opening of the mask completely.
cp_fab_package("${p}")
string(CONCAT text "G36*\nX13000000Y-11000000D02*\nG01*\nX19000000Y-11000000D01*\n"
  "X19000000Y-17000000D01*\nX13000000Y-17000000D01*\nX13000000Y-11000000D01*\nG37*\n")
cp_fab_draw("${p}/fab-mini-F_Silkscreen.gto" "${text}")
cp_fab_limits("legend area")
cp_fab_expect_failure("${report}" "silk_clearance" "below_limit" "" "" "legend area")

# Each pad of the Gerber files is in the netlist.
cp_fab_package("${p}")
file(READ "${p}/fab-mini.d356" text)
string(REGEX REPLACE "327LED_A[^\n]*\n" "" text "${text}")
file(WRITE "${p}/fab-mini.d356" "${text}")
cp_fab_change("${p}/fab-mini-F_Cu.gtl" "X15000000Y-7000000D02*\nX20000000Y-7000000D01*\n" "")
cp_fab_limits("short netlist")
cp_fab_expect_failure("${report}" "connections" "point_missing" "" "" "short netlist")

cp_fab_package("${p}")
file(READ "${p}/fab-mini.d356" text)
string(REGEX REPLACE "327[^\n]* C1 [^\n]*\n" "" text "${text}")
file(WRITE "${p}/fab-mini.d356" "${text}")
cp_fab_limits("pad on the bottom")
cp_fab_expect_failure("${report}" "connections" "point_missing" "C1 pin 1" "" "pad on the bottom")

# An outline in short parts is one closed line.
cp_fab_package("${p}")
string(CONCAT text "X1000000Y0D02*\nX15000000Y0D01*\nX15000000Y0D02*\nX15008000Y0D01*\n"
  "X15008000Y0D02*\nX29000000Y0D01*")
cp_fab_change("${p}/fab-mini-Edge_Cuts.gm1" "X1000000Y0D02*\nX29000000Y0D01*" "${text}")
cp_fab_limits("short lines")
cp_fab_expect_state("${report}" "edge_clearance" "pass" "short lines")

# An aperture macro with line breaks is the same as one without them.
foreach(space "\n" "")
  string(CONCAT text "%AMFreePoly0*\n4,1,4,-0.750000,-0.750000,0.750000,-0.750000,${space}"
    "0.750000,0.750000,-0.750000,0.750000,${space}-0.750000,-0.750000,$1*%\n%ADD14")
  cp_fab_package("${p}")
  cp_fab_change("${p}/fab-mini-F_Cu.gtl" "%ADD14C,1.500000*%" "${text}FreePoly0,0.000000*%")
  cp_fab_limits("macro")
  cp_fab_expect_state("${report}" "connections" "pass" "macro")
  cp_fab_expect_state("${report}" "clearance" "pass" "macro")
endforeach()

# A legend inside of an opening, away from all edges.
cp_fab_package("${p}")
cp_fab_draw("${p}/fab-mini-F_Silkscreen.gto"
  "%ADD90C,0.15*%\nD90*\nX4900000Y-8800000D02*\nG01*\nX5100000Y-8800000D01*\n")
cp_fab_limits("legend inside")
cp_fab_expect_failure("${report}" "silk_clearance" "below_limit" "" "" "legend inside")

# More than 512 objects near one place do not hide the nearest one.
cp_fab_package("${p}")
set(text "%TO.N,GND*%\nD16*\n")
foreach(i RANGE 0 599)
  math(EXPR x "2000000+${i}*40000")
  math(EXPR y "${x}+1000")
  string(APPEND text "X${x}Y-17300000D02*\nX${y}Y-17300000D01*\n")
endforeach()
string(APPEND text "X28500000Y-17850000D02*\nX28400000Y-17850000D01*\n")
cp_fab_draw("${p}/fab-mini-F_Cu.gtl" "${text}")
cp_fab_limits("many objects")
cp_fab_expect_failure("${report}" "edge_clearance" "below_limit" "" "" "many objects")

# Many flashes at one place, many equal drawings and many points: the check
# ends in time. It has a result, or it says that it reached a limit.
cp_fab_package("${p}")
string(REPEAT "X50000000Y-50000000D03*\n" 800 text)
cp_fab_draw("${p}/fab-mini-B_Cu.gbl" "D10*\n${text}")
cp_fab_limits("equal flashes" --board "${fab_board}")
cp_fab_expect_failure("${report}" "copper" "copper_extra" "" "fab-mini-B_Cu.gbl" "equal flashes")
cp_fab_package("${p}")
string(REPEAT "(xy 5 4.5) " 20000 text)
string(CONCAT text "(gr_poly (pts ${text} (xy 25 4.5)) (stroke (width 0.05) (type solid)) (fill no)"
  " (layer \"Edge.Cuts\")) (gr_text \"FAB TEST A\"")
file(COPY_FILE "${fab_board}" "${base}/changed.kicad_pcb")
cp_fab_change("${base}/changed.kicad_pcb" "(gr_text \"FAB TEST A\"" "${text}")
cp_fab_limits("many points" --board "${base}/changed.kicad_pcb")
cp_fab_state("${report}" "outline" state)
if(state STREQUAL "pass")
  message(FATAL_ERROR "An outline with another polygon passes: ${report}")
endif()

# Many equal holes: each pair of them is too near.
cp_fab_package("${p}")
string(REPEAT "X20.0Y-11.0\n" 30000 text)
cp_fab_change("${p}/fab-mini-PTH.drl" "X20.0Y-11.0\n" "${text}")
cp_fab_limits("equal holes" --board "${fab_board}")
cp_fab_expect_failure("${report}" "via_hole_to_hole" "below_limit" "via" "via" "equal holes")
cp_fab_expect_reason("${report}" "drill" "limit_reached" "" "equal holes")

# Many rotation records for many parts.
set(records "")
foreach(i RANGE 0 899)
  string(APPEND records ",{\"footprint\":\"F\",\"value\":\"v${i}\",\"side\":\"top\",\"correction\":0,"
    "\"pin\":\"1\",\"pin_angle\":0,\"turns\":\"clockwise\",\"source\":\"s\",\"evidence\":\"e\"}")
endforeach()
string(SUBSTRING "${records}" 1 -1 records)
file(WRITE "${base}/records.json" "{\"schema\":\"copperline.rotation-records.v1\","
  "\"assembler\":\"Fixture\",\"records\":[${records}]}")
set(text "Ref,Val,Package,PosX,PosY,Rot,Side\n")
foreach(i RANGE 0 1999)
  math(EXPR value "${i}%900")
  string(APPEND text "R${i},v${value},F,1,1,0,top\n")
endforeach()
file(WRITE "${p}/fab-mini-pos.csv" "${text}")
cp_fab_limits("many records" --rotations "${base}/records.json")
cp_fab_expect_reason("${report}" "rotation" "rotation_not_reviewed" "" "many records")
message(STATUS "PASS installed_fab_faults")
