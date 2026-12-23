# Ticket #22 with the pinned KiCad 10: the net of each class in the netlist, and
# the design rule check of small boards. One board is inside each limit. On the
# others each object is outside one limit, and KiCad must name its rule.
cmake_policy(SET CMP0054 NEW)
set(real_case "constraints-real-kicad")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
file(COPY "${FIXTURES}/constraints" DESTINATION "${base}")
set(input "${base}/constraints")
set(name constraint-board)
short_profile(Device power Resistor_SMD)
set(profile short)

copperline("schematic" 0 generate schematic "${input}/board.plan.json"
  --output "${base}/project")
copperline("constraints" 0 generate constraints
  "${input}/nominal.constraints.json" --project "${base}/project"
  --output "${base}/rules")
cp_json_assert_on("${out}" "constraints: changed" changed)
file(COPY_FILE "${base}/project/${name}.kicad_pro" "${base}/generated.kicad_pro")
foreach(extension IN ITEMS kicad_pro kicad_dru)
  file(COPY_FILE "${base}/rules/${name}.${extension}"
    "${base}/project/${name}.${extension}")
endforeach()

# KiCad gives each net its class, and the sheets still pass.
electrical_rules("${base}/project" ${name})
kicad("netlist" sch export netlist --format kicadsexpr --output
  "${base}/classes.net" "${base}/project/${name}.kicad_sch")
file(READ "${base}/classes.net" text)
string(REGEX MATCHALL "\\(name \"[^\"]*\"\\)[ \n\t]*\\(class \"[^\"]*\"\\)" found
  "${text}")
set(classes "")
foreach(item IN LISTS found)
  string(REGEX REPLACE "^\\(name \"([^\"]*)\"\\)[ \n\t]*\\(class \"([^\"]*)\"\\)$"
    "\\1=\\2" item "${item}")
  list(APPEND classes "${item}")
endforeach()
list(SORT classes)
cp_assert_eq("${classes}" "/DATA+=PAIR;/DATA-=PAIR;/FB=SIGNAL;/GND=RETURN;/LEFT/SENSE=SIGNAL;/RIGHT/SENSE=SIGNAL;/V24=POWER;/V24F=POWER;/V5=LOGIC"
  "the class of each net")

# Boards. A track is a horizontal line of 20 mm.
function(board_begin)
  string(CONCAT text "(kicad_pcb (version 20260206) (generator \"copperline-test\")\n"
    "(general (thickness 1.6)) (paper \"A4\")\n"
    "(layers (0 \"F.Cu\" signal) (4 \"In1.Cu\" signal) (6 \"In2.Cu\" signal)"
    " (2 \"B.Cu\" signal) (25 \"Edge.Cuts\" user))\n"
    "(setup (pad_to_mask_clearance 0))\n"
    "(gr_rect (start 0 0) (end 120 90) (stroke (width 0.1) (type solid))"
    " (fill no) (layer \"Edge.Cuts\"))\n")
  set(board "${text}" PARENT_SCOPE)
endfunction()

function(track net x y width layer)
  math(EXPR end "${x}+20")
  string(APPEND board "(segment (start ${x} ${y}) (end ${end} ${y})"
    " (width ${width}) (layer \"${layer}\") (net \"${net}\"))\n")
  set(board "${board}" PARENT_SCOPE)
endfunction()

function(via net x y size drill)
  string(APPEND board "(via (at ${x} ${y}) (size ${size}) (drill ${drill})"
    " (layers \"F.Cu\" \"B.Cu\") (net \"${net}\"))\n")
  set(board "${board}" PARENT_SCOPE)
endfunction()

# A hole without copper, as for a screw.
function(hole x y drill)
  string(APPEND board "(footprint \"Hole\" (layer \"F.Cu\") (at ${x} ${y})"
    " (attr board_only exclude_from_pos_files exclude_from_bom)"
    " (pad \"\" np_thru_hole circle (at 0 0) (size ${drill} ${drill})"
    " (drill ${drill}) (layers \"*.Cu\" \"*.Mask\")))\n")
  set(board "${board}" PARENT_SCOPE)
endfunction()

function(zone net x y layer)
  math(EXPR right "${x}+10")
  math(EXPR bottom "${y}+10")
  string(APPEND board "(zone (net \"${net}\") (layer \"${layer}\") (hatch edge 0.5)"
    " (connect_pads (clearance 0.2)) (min_thickness 0.2)"
    " (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3))"
    " (polygon (pts (xy ${x} ${y}) (xy ${right} ${y}) (xy ${right} ${bottom})"
    " (xy ${x} ${bottom}))))\n")
  set(board "${board}" PARENT_SCOPE)
endfunction()

# Write the board next to the generated files, and set violations to one line
# for each violation: type, severity and description.
function(check_board label out_violations)
  set(directory "${base}/${label}")
  file(MAKE_DIRECTORY "${directory}")
  foreach(extension IN ITEMS kicad_pro kicad_dru)
    if(NOT "${extension}" IN_LIST ARGN)
      file(COPY_FILE "${base}/rules/${name}.${extension}"
        "${directory}/${name}.${extension}")
    endif()
  endforeach()
  file(WRITE "${directory}/${name}.kicad_pcb" "${board})\n")
  kicad("${label}: DRC" pcb drc --severity-all --format json --output
    "${directory}/drc.json" "${directory}/${name}.kicad_pcb")
  file(READ "${directory}/drc.json" text)
  string(JSON count LENGTH "${text}" violations)
  set(lines "")
  set(index 0)
  while(index LESS count)
    string(JSON type GET "${text}" violations ${index} type)
    string(JSON severity GET "${text}" violations ${index} severity)
    string(JSON description GET "${text}" violations ${index} description)
    if(NOT type MATCHES "_dangling$")
      string(REPLACE ";" "," description "${description}")
      list(APPEND lines "${type}|${severity}|${description}")
    endif()
    math(EXPR index "${index}+1")
  endwhile()
  set(${out_violations} "${lines}" PARENT_SCOPE)
endfunction()

# The rules that the violations name, one time each.
function(rules_of violations out_rules)
  set(rules "")
  foreach(line IN LISTS ${violations})
    if(line MATCHES "\\|error\\|.*rule '(copperline [^']*)'")
      list(APPEND rules "${CMAKE_MATCH_1}")
    else()
      list(APPEND rules "other: ${line}")
    endif()
  endforeach()
  list(REMOVE_DUPLICATES rules)
  list(SORT rules)
  set(${out_rules} "${rules}" PARENT_SCOPE)
endfunction()

# Inside each limit. The width of each class is its minimum or is between the
# minimum and the preferred default.
board_begin()
track("/V24" 5 5 1 "F.Cu")
track("/V24" 5 8 0.60973 "F.Cu")
track("/V24F" 5 11 5 "B.Cu")
track("/V5" 5 17 0.235314 "F.Cu")
track("/V5" 5 17 0.48447 "In1.Cu")
track("/GND" 5 20 0.60973 "F.Cu")
track("/GND" 5 20 1.596961 "In2.Cu")
track("/FB" 5 23 0.1 "F.Cu")
track("/LEFT/SENSE" 5 24 0.1 "In1.Cu")
track("/RIGHT/SENSE" 5 25 0.12 "B.Cu")
track("/DATA+" 5 27 0.15 "F.Cu")
track("/DATA-" 5 27.45 0.3 "F.Cu")
via("/GND" 40 20 0.5 0.3)
check_board(inside found)
cp_assert_eq("${found}" "" "a board inside each limit")

# Outside one limit each.
board_begin()
track("/V24" 5 5 0.609729 "F.Cu")
track("/V24F" 5 10 5.1 "F.Cu")
track("/V5" 5 20 0.235 "F.Cu")
track("/V5" 5 20 0.48 "In1.Cu")
track("/GND" 5 24 0.6 "F.Cu")
track("/GND" 5 24 1.59 "In1.Cu")
track("/FB" 5 28 0.09 "F.Cu")
track("/RIGHT/SENSE" 5 28 0.09 "In1.Cu")
track("/DATA+" 5 32 0.31 "F.Cu")
track("/V24" 5 36 1 "In1.Cu")
track("/DATA-" 5 40 0.2 "In2.Cu")
track("/STRAY" 5 44 0.2 "F.Cu")
track("/FB" 5 0.2 0.1 "F.Cu")
track("/FB" 50 5 0.2 "F.Cu")
track("/V5" 50 5.33 0.3 "F.Cu")
via("/GND" 50 20 0.6 0.15)
via("/GND" 55 20 0.4 0.2)
via("/GND" 60 20 0.45 0.3)
via("/GND" 65 20 0.5 0.3)
via("/GND" 65.5 20 0.5 0.3)
track("/STRAY" 50 40 0.09 "F.Cu")
hole(90 30 2)
track("/FB" 80 31.24 0.1 "F.Cu")
via("/STRAY" 100 50 0.6 0.3)
zone("/V24" 50 60 "In1.Cu")
zone("/STRAY" 80 60 "B.Cu")
check_board(outside found)
rules_of(found rules)
set(expected
  "copperline creepage LOGIC SIGNAL"
  "copperline no net class"
  "copperline no routing PAIR inner"
  "copperline no routing POWER inner"
  "copperline process annular_width"
  "copperline process clearance"
  "copperline process edge_clearance"
  "copperline process hole_clearance"
  "copperline process hole_size"
  "copperline process hole_to_hole"
  "copperline process track_width"
  "copperline process via_diameter"
  "copperline width LOGIC inner"
  "copperline width LOGIC outer"
  "copperline width PAIR outer"
  "copperline width POWER outer"
  "copperline width RETURN inner"
  "copperline width RETURN outer"
  "copperline width SIGNAL inner"
  "copperline width SIGNAL outer")
cp_assert_eq("${rules}" "${expected}" "one object outside each limit")

# The step of one nanometre at the minimum of the class POWER.
set(exact ${found})
list(FILTER exact INCLUDE REGEX "actual 0.609729 mm")
list(LENGTH exact count)
cp_assert_eq("${count}" "1" "a width one nanometre below the minimum")
# A track, a via and a zone without a class, and a track and a zone on a layer
# that the class does not use.
foreach(expected IN ITEMS "no net class=4" "no routing POWER inner=2")
  string(REPLACE "=" ";" expected "${expected}")
  list(GET expected 0 rule)
  list(GET expected 1 count)
  set(some ${found})
  list(FILTER some INCLUDE REGEX "rule 'copperline ${rule}'")
  list(LENGTH some some_count)
  cp_assert_eq("${some_count}" "${count}" "objects of the rule ${rule}")
endforeach()

# Without the rules the same board does not show the width of its class.
check_board(without-rules found kicad_dru)
string(FIND "${found}" "0.609729" at)
cp_assert_eq("${at}" "-1" "the net class alone has no minimum width")

# One error in the file disables the width of the class without a message.
file(COPY_FILE "${base}/rules/${name}.kicad_dru" "${base}/correct.kicad_dru")
file(READ "${base}/correct.kicad_dru" text)
function(damaged label rule)
  file(WRITE "${base}/rules/${name}.kicad_dru" "${text}(rule \"added\" ${rule}\n")
  check_board(damaged-${label} found)
  if("${found}" MATCHES "copperline width POWER")
    cp_fail("The rules stay active after an error: ${label}")
  endif()
endfunction()
damaged(name "(constraint unknown (min 1mm)))")
damaged(bracket "(constraint clearance (min 1mm))")
damaged(condition "(condition \"A.Unknown == 1\") (constraint clearance (min 1mm)))")
file(COPY_FILE "${base}/correct.kicad_dru" "${base}/rules/${name}.kicad_dru")

# Each pair of classes. The gap is 0.15 mm next to POWER and 0.11 mm for the
# others. The second value is above the clearance of the process and below the
# creepage distance. Widths and gaps are in micrometres.
board_begin()
set(of_POWER /V24 /V24F 700)
set(of_LOGIC /V5 - 300)
set(of_RETURN /GND - 700)
set(of_SIGNAL /FB /LEFT/SENSE 200)
set(of_PAIR /DATA+ /DATA- 300)
set(expected "")
set(line 4)
foreach(pair IN ITEMS POWER/POWER POWER/LOGIC POWER/RETURN POWER/SIGNAL
    POWER/PAIR LOGIC/RETURN LOGIC/SIGNAL LOGIC/PAIR RETURN/SIGNAL RETURN/PAIR
    SIGNAL/SIGNAL SIGNAL/PAIR PAIR/PAIR)
  string(REPLACE "/" ";" ends "${pair}")
  list(GET ends 0 left)
  list(GET ends 1 right)
  list(GET of_${left} 0 net)
  list(GET of_${left} 2 width)
  list(GET of_${right} 2 other_width)
  set(gap 110)
  if(left STREQUAL "POWER")
    set(gap 150)
    list(APPEND expected "copperline clearance ${left} ${right}")
  endif()
  if(left STREQUAL right)
    list(GET of_${right} 1 partner)
  else()
    list(GET of_${right} 0 partner)
  endif()
  math(EXPR distance "(${width}+${other_width})/2+${gap}")
  track("${net}" 5 ${line} 0.${width} "F.Cu")
  track("${partner}" 5 ${line}.${distance} 0.${other_width} "F.Cu")
  list(APPEND expected "copperline creepage ${left} ${right}")
  math(EXPR line "${line}+6")
endforeach()
check_board(pairs found)
rules_of(found rules)
# The total length of each DATA net is above its limit here. See the next board.
list(FILTER rules EXCLUDE REGEX "data-pair$")
list(SORT expected)
cp_assert_eq("${rules}" "${expected}" "each pair of classes")

# The limits of the obligations: 100 mm against 80 mm, a difference of 40 mm
# against 2 mm, and one via against none.
board_begin()
foreach(x IN ITEMS 5 25 45 65 85)
  track("/DATA+" ${x} 10 0.2 "F.Cu")
endforeach()
foreach(x IN ITEMS 5 25 45)
  track("/DATA-" ${x} 20 0.2 "F.Cu")
endforeach()
via("/DATA-" 65 20 0.6 0.3)
check_board(obligations found)
rules_of(found rules)
cp_assert_eq("${rules}" "copperline skew data-pair;copperline track_length data-pair;copperline via_count data-vias"
  "the limits of the obligations")

# What the rules cannot find. A pad with its own clearance hides the clearance
# rule, and a pad without a net has the clearance of the process only. The
# report names both. A pad without a local value shows that the rule is active.
function(pad net x y clearance)
  set(local "")
  if(NOT clearance STREQUAL "")
    set(local " (clearance ${clearance})")
  endif()
  set(owner "")
  if(NOT net STREQUAL "")
    set(owner " (net \"${net}\")")
  endif()
  string(APPEND board "(footprint \"Pad\" (layer \"F.Cu\") (at ${x} ${y})"
    " (attr smd board_only exclude_from_pos_files exclude_from_bom)"
    " (pad \"1\" smd rect (at 0 0) (size 1 1) (layers \"F.Cu\")${owner}${local}))\n")
  set(board "${board}" PARENT_SCOPE)
endfunction()

function(check_pad label net clearance)
  board_begin()
  track("/V24" 5 10 1 "F.Cu")
  pad("${net}" 15 11.12 "${clearance}")
  check_board(pad-${label} found)
  rules_of(found rules)
  cp_assert_eq("${rules}" "${ARGN}" "a pad 0.12 mm from V24: ${label}")
endfunction()

check_pad(rule "/GND" "" "copperline clearance POWER RETURN"
  "copperline creepage POWER RETURN")
check_pad(local "/GND" 0.1 "copperline creepage POWER RETURN")
check_pad(no-net "" "")

# A shape without a net next to V24, and a shape that divides the creepage path
# to GND in two gaps of 0.22 mm.
board_begin()
track("/V24" 5 10 1 "F.Cu")
string(APPEND board "(gr_rect (start 5 10.72) (end 25 11) (stroke (width 0)"
  " (type solid)) (fill yes) (layer \"F.Cu\"))\n")
track("/GND" 5 11.72 1 "F.Cu")
track("/V24" 5 30 1 "F.Cu")
string(APPEND board "(gr_line (start 5 30.67) (end 25 30.67)"
  " (stroke (width 0.1) (type solid)) (layer \"F.Cu\"))\n")
check_board(shape-without-net found)
cp_assert_eq("${found}" "" "a shape without a net")

# Creepage around the edge. The path is 2.1 mm, and the rule has 8 mm here.
file(READ "${base}/rules/${name}.kicad_dru" text)
file(WRITE "${base}/kept.kicad_dru" "${text}")
string(REPLACE "(constraint creepage (min 0.6mm))"
  "(constraint creepage (min 8mm))" text "${text}")
file(WRITE "${base}/rules/${name}.kicad_dru" "${text}")
board_begin()
track("/V24" 5 0.75 0.7 "F.Cu")
track("/GND" 5 0.75 0.7 "B.Cu")
check_board(two-sides found)
cp_assert_eq("${found}" "" "creepage between the sides of the board")
board_begin()
track("/V24" 5 10 1 "F.Cu")
track("/GND" 5 15 1 "F.Cu")
check_board(one-side found)
rules_of(found rules)
cp_assert_eq("${rules}" "copperline creepage POWER RETURN"
  "creepage on one side of the board")
# KiCad adds the way around a slot of 0.1 mm to the path.
string(APPEND board "(gr_rect (start 0.5 12.45) (end 30 12.55)"
  " (stroke (width 0.05) (type solid)) (fill no) (layer \"Edge.Cuts\"))\n")
check_board(narrow-slot found)
cp_assert_eq("${found}" "" "creepage around a narrow slot")
file(COPY_FILE "${base}/kept.kicad_dru" "${base}/rules/${name}.kicad_dru")

# The stored fills of two zones with a gap of 0.05 mm. The creepage rule finds
# it. Without this rule KiCad finds nothing, and a track is the control. A zone
# without a pad always gives the warning isolated_copper.
set(isolated "other: isolated_copper|warning|Isolated copper fill")
function(filled net x layer)
  math(EXPR right "${x}+10")
  set(corners "(xy ${x} 5) (xy ${right} 5) (xy ${right} 15) (xy ${x} 15)")
  if(NOT ARGN STREQUAL "")
    set(corners "(xy ${ARGN} 5) (xy ${right} 5) (xy ${right} 15) (xy ${ARGN} 15)")
  endif()
  string(APPEND board "(zone (net \"${net}\") (layer \"${layer}\") (hatch edge 0.5)"
    " (connect_pads (clearance 0)) (min_thickness 0.2)"
    " (fill yes (thermal_gap 0.3) (thermal_bridge_width 0.3))"
    " (polygon (pts ${corners})) (filled_polygon (layer \"${layer}\")"
    " (pts ${corners})))\n")
  set(board "${board}" PARENT_SCOPE)
endfunction()

file(READ "${base}/kept.kicad_dru" text)
string(REGEX REPLACE "\\(rule \"copperline creepage [^\n]*\n[^\n]*\n[^\n]*\n[^\n]*\n"
  "" text "${text}")
file(WRITE "${base}/rules/${name}.kicad_dru" "${text}")
board_begin()
filled("/V24" 10 "F.Cu")
filled("/GND" 20 "F.Cu" 20.05)
check_board(zones-without-creepage found)
rules_of(found rules)
cp_assert_eq("${rules}" "${isolated}" "two zones without a creepage rule")
board_begin()
filled("/V24" 10 "F.Cu")
track("/GND" 10 15.55 1 "F.Cu")
check_board(zone-and-track found)
rules_of(found rules)
cp_assert_eq("${rules}" "copperline clearance POWER RETURN;${isolated}"
  "a zone and a track without a creepage rule")
file(COPY_FILE "${base}/kept.kicad_dru" "${base}/rules/${name}.kicad_dru")
board_begin()
filled("/V24" 10 "F.Cu")
filled("/GND" 20 "F.Cu" 20.05)
check_board(zones found)
rules_of(found rules)
cp_assert_eq("${rules}" "copperline creepage POWER RETURN;${isolated}"
  "two zones with a creepage rule")

# A copper line with a net on a layer that its class does not use.
board_begin()
string(APPEND board "(gr_line (start 5 10) (end 25 10) (stroke (width 1)"
  " (type solid)) (layer \"In1.Cu\") (net \"/V24\"))\n")
check_board(graphic found)
rules_of(found rules)
cp_assert_eq("${rules}" "copperline no routing POWER inner" "a copper line")

# Unusual names of a net. KiCad gives it the class, and the rules stay active.
file(COPY "${base}/project/" DESTINATION "${base}/names")
file(REMOVE "${base}/names/${name}.kicad_dru")
file(COPY_FILE "${base}/generated.kicad_pro" "${base}/names/${name}.kicad_pro")
file(READ "${base}/names/${name}.kicad_sch" text)
string(REPLACE "(label \"DATA+\"" "(label \"~{D}$A@B%[0]\"" text "${text}")
file(WRITE "${base}/names/${name}.kicad_sch" "${text}")
copperline("names" 0 generate constraints "${input}/nominal.constraints.json"
  --project "${base}/names" --output "${base}/names-rules")
foreach(extension IN ITEMS kicad_pro kicad_dru)
  file(COPY_FILE "${base}/names-rules/${name}.${extension}"
    "${base}/names/${name}.${extension}")
  file(COPY_FILE "${base}/names-rules/${name}.${extension}"
    "${base}/rules/${name}.${extension}")
endforeach()
kicad("names" sch export netlist --format kicadsexpr --output
  "${base}/names.net" "${base}/names/${name}.kicad_sch")
file(READ "${base}/names.net" text)
string(REGEX MATCH "\\(name \"/~{D}[^\"]*\"\\)[ \n\t]*\\(class \"PAIR\"\\)" found
  "${text}")
if(found STREQUAL "")
  cp_fail("the unusual name has no class")
endif()
board_begin()
track("/V24" 5 10 0.3 "F.Cu")
track("/~{D}$A@B%[0]" 5 20 0.31 "F.Cu")
check_board(names-board found)
rules_of(found rules)
cp_assert_eq("${rules}" "copperline width PAIR outer;copperline width POWER outer"
  "the rules with an unusual name")

check_installation()
message(STATUS "PASS installed_constraints_real_kicad")
