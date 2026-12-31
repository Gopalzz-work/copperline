# Ticket #15 with the pinned KiCad 10. Each kind of drawing fault gives its
# finding, KiCad connects what the findings say, and an electrical error stays an
# error when the drawing has no finding.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-drawings")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
include("${SCRIPTS}/check_units.cmake" NO_POLICY_SCOPE)
short_profile(Device power Amplifier_Operational)
set(profile short)
set(name dual-follower)
file(COPY "${FIXTURES}/schematic-check/project/" DESTINATION "${base}/plain")

# Copy the plain project and add objects to its root sheet.
function(variant to)
  file(COPY "${base}/plain/" DESTINATION "${base}/${to}")
  set(text "")
  set(number 0)
  foreach(object IN LISTS ARGN)
    math(EXPR number "${number} + 1")
    string(RANDOM LENGTH 12 ALPHABET 0123456789 RANDOM_SEED ${number} id)
    string(APPEND text "\t(${object} (uuid \"aaaaaaaa-0000-4000-8000-${id}\"))\n")
  endforeach()
  cp_schem_edit("${base}/${to}/${name}.kicad_sch" "\t(sheet_instances"
    "${text}\t(sheet_instances")
endfunction()

function(wire out x1 y1 x2 y2)
  set(${out} "wire (pts (xy ${x1} ${y1}) (xy ${x2} ${y2})) (stroke (width 0) (type default))" PARENT_SCOPE)
endfunction()

function(note out x y size words)
  set(${out} "text \"${words}\" (exclude_from_sim no) (at ${x} ${y} 0) (effects (font (size ${size} ${size})) (justify left bottom))" PARENT_SCOPE)
endfunction()

function(label out words x y)
  set(${out} "label \"${words}\" (at ${x} ${y} 0) (effects (font (size 1.27 1.27)) (justify left bottom))" PARENT_SCOPE)
endfunction()

# Make a review. The project does not change, and rules has the sorted rules of
# the drawing findings.
function(review directory status)
  cp_snapshot("${base}/${directory}" before)
  copperline("${directory}" "${status}" generate review "${base}/${directory}"
    --output "${base}/${directory}-review" ${ARGN})
  cp_snapshot("${base}/${directory}" after)
  cp_assert_unchanged("${before}" "${after}" "${directory}")
  string(JSON count LENGTH "${out}" drawing findings)
  set(rules "")
  if(count GREATER 0)
    math(EXPR last "${count} - 1")
    foreach(index RANGE ${last})
      string(JSON rule GET "${out}" drawing findings ${index} rule)
      list(APPEND rules "${rule}")
    endforeach()
  endif()
  list(SORT rules)
  set(rules "${rules}" PARENT_SCOPE)
  set(out "${out}" PARENT_SCOPE)
endfunction()

# The plain project has one error of KiCad and a clear drawing.
review(plain 3)
cp_assert_eq("${rules}" "" "plain: drawing findings")
cp_json_assert_eq("${out}" "errors" "plain" result)
cp_json_assert_eq("${out}" "errors" "plain" electrical result)
cp_json_assert_eq("${out}" "1" "plain" electrical errors)
cp_json_assert_eq("${out}" "no_findings" "plain" drawing result)
cp_json_assert_on("${out}" "plain: complete" complete)
cp_json_assert_on("${out}" "plain: black and white" drawing print
  drawings_are_black_and_white)
file(GLOB drawings "${base}/plain-review/drawings/*.svg")
list(LENGTH drawings count)
cp_assert_eq("${count}" "3" "plain: drawings")
foreach(drawing IN LISTS drawings)
  file(READ "${drawing}" text)
  if(NOT text MATCHES "<path" OR NOT text MATCHES "</svg>[ \r\n]*$")
    cp_fail("plain: ${drawing} is not a complete drawing")
  endif()
endforeach()
kicad_nets("${base}/plain" ${name} plain_nets components)

# KiCad does not say that unit 2 of U2 is not fitted. The review says that the
# list is not certain.
file(COPY "${UNITS}/project/" DESTINATION "${base}/units")
review(units 3)
cp_json_assert_on("${out}" "units: complete" complete)
set_statement("${base}/units/outer.kicad_sch" "(dnp no)" "(dnp yes)" "(sheet\n"
  "\"LEFT\"" "(sheet\n")
file(REMOVE_RECURSE "${base}/units-review")
review(units 3)
cp_json_assert_off("${out}" "units: complete" complete)
cp_json_assert_eq("${out}" "unit_attributes_differ" "units" electrical
  unfitted_problem reason)
cp_json_assert_eq("${out}" "U2" "units" electrical unit_differences 0 reference)

# Faults that look connected. KiCad has the same nets as before.
wire(one 152.4 50.8 177.8 50.8)
label(one_name OUT_A 154.94 50.8)
wire(two 165.1 50.8 165.1 63.5)
label(two_name OUT_B 165.1 63.5)
wire(three 190.5 50.8 203.2 50.8)
label(three_name OUT_A 193.04 50.8)
wire(four 203.2 51.435 203.2 63.5)
label(four_name OUT_B 203.2 63.5)
variant(open ${one} ${one_name} ${two} ${two_name} ${three} ${three_name}
  ${four} ${four_name})
review(open 3)
cp_assert_eq("${rules}" "looks_connected;near_miss;near_miss;off_grid"
  "open: drawing findings")
kicad_nets("${base}/open" ${name} nets components)
cp_assert_eq("${nets}" "${plain_nets}" "open: KiCad connects nothing")

# A label joins wires that cross without a dot. A sheet pin connects to the
# middle of a wire, and a pin beside a label does not.
# A directive joins the wires as a label does.
wire(one 152.4 50.8 177.8 50.8)
label(one_name OUT_A 154.94 50.8)
wire(two 165.1 38.1 165.1 63.5)
label(two_name OUT_B 165.1 63.5)
label(cross_name OUT_A 165.1 50.8)
set(directive "netclass_flag \"\" (length 2.54) (shape round) (at 165.1 50.8 0) (effects (font (size 1.27 1.27))) (property \"Netclass\" \"Default\" (at 167.64 46.99 0) (effects (font (size 1.27 1.27)) (hide yes)))")
variant(crossing ${one} ${one_name} ${two} ${two_name})
review(crossing 3)
cp_assert_eq("${rules}" "" "crossing: drawing findings")
kicad_nets("${base}/crossing" ${name} nets components)
cp_assert_eq("${nets}" "${plain_nets}" "crossing: KiCad connects nothing")
variant(crossed ${one} ${one_name} ${two} ${two_name} ${cross_name})
variant(directed ${one} ${one_name} ${two} ${two_name} ${directive})
foreach(variant IN ITEMS crossed directed)
  review(${variant} 3)
  cp_assert_eq("${rules}" "looks_separate" "${variant}: drawing findings")
  kicad_nets("${base}/${variant}" ${name} nets components)
  if(nets STREQUAL plain_nets)
    cp_fail("${variant}: KiCad does not connect the wires at the crossing")
  endif()
endforeach()

# A wire goes past the supply pin of a child sheet and does not end there. Its
# end is a near miss, and the pin has no finding, because KiCad connects it.
file(COPY "${base}/plain/" DESTINATION "${base}/passing")
cp_schem_edit("${base}/passing/${name}.kicad_sch" "(xy 25.4 25.4)"
  "(xy 25.4 24.765)")
cp_schem_edit("${base}/passing/${name}.kicad_sch" "(xy 22.86 25.4)"
  "(xy 25.4 33.02)")
cp_schem_edit("${base}/passing/${name}.kicad_sch" "(at 22.86 25.4 180)"
  "(at 25.4 33.02 180)")
review(passing 3)
cp_assert_eq("${rules}" "near_miss;off_grid" "passing: drawing findings")
kicad_nets("${base}/passing" ${name} nets components)
cp_assert_eq("${nets}" "${plain_nets}" "passing: KiCad connects the pin")

# With a wire end at the same place, the order of the objects in the file
# decides if KiCad connects both wires, so this is an error.
file(COPY "${base}/passing/" DESTINATION "${base}/ending")
wire(object 12.7 25.4 25.4 25.4)
label(object_name OUT_A 12.7 25.4)
cp_schem_edit("${base}/ending/${name}.kicad_sch" "\t(sheet_instances"
  "\t(${object} (uuid \"aaaaaaaa-0000-4000-8000-000000000001\"))\n\t(${object_name} (uuid \"aaaaaaaa-0000-4000-8000-000000000002\"))\n\t(sheet_instances")
review(ending 3)
cp_assert_eq("${rules}" "looks_connected;near_miss;off_grid"
  "ending: drawing findings")

# Three ends without a dot. KiCad connects them.
wire(two 165.1 50.8 177.8 50.8)
wire(one 152.4 50.8 165.1 50.8)
wire(three 165.1 50.8 165.1 63.5)
variant(joined ${one} ${one_name} ${two} ${three} ${two_name})
review(joined 3)
cp_assert_eq("${rules}" "missing_dot" "joined: drawing findings")
kicad_nets("${base}/joined" ${name} nets components)
if(nets STREQUAL plain_nets)
  cp_fail("joined: KiCad does not connect three ends without a dot")
endif()

# The other faults, each at its own place.
set(objects "")
wire(object 152.4 25.4 177.8 25.4)
list(APPEND objects "${object}")
wire(object 165.1 17.78 165.1 33.02)
list(APPEND objects "${object}" "junction (at 165.1 25.4) (diameter 0) (color 0 0 0 0)"
  "junction (at 172.72 25.4) (diameter 0) (color 0 0 0 0)")
wire(object 190.5 25.4 203.2 33.02)
list(APPEND objects "${object}")
note(object 152.4 76.2 1.27 "First text")
list(APPEND objects "${object}")
note(object 157.48 76.2 1.27 "Second text")
list(APPEND objects "${object}")
wire(object 190.5 76.2 215.9 76.2)
list(APPEND objects "${object}")
note(object 195.58 77.0 1.27 "Text on a wire")
list(APPEND objects "${object}")
note(object 29.5 56.5 1.27 "XX")
list(APPEND objects "${object}")
note(object 200 185 1.27 "In the title block")
list(APPEND objects "${object}")
note(object 280 120 1.27 "Outside")
list(APPEND objects "${object}")
note(object 152.4 101.6 0.8 "Small")
list(APPEND objects "${object}")
list(APPEND objects "text \"Coloured\" (exclude_from_sim no) (at 152.4 114.3 0) (effects (font (size 1.27 1.27) (color 194 0 0 1)) (justify left bottom))"
  "text \"See page 9\" (exclude_from_sim no) (at 190.5 114.3 0) (effects (font (size 1.27 1.27)) (justify left bottom) (href \"#9\"))")
variant(faults ${objects})
cp_schem_edit("${base}/faults/bias.kicad_sch" "(hierarchical_label \"BIAS\""
  "(hierarchical_label \"BIASED\"")
review(faults 3)
cp_assert_eq("${rules}" "broken_page_link;false_junction;four_way_junction;off_page;own_colour;port_without_sheet_pin;port_without_sheet_pin;sheet_pin_without_port;sheet_pin_without_port;slanted_wire;small_text;text_on_symbol;text_overlap;title_block_covered;wire_through_text"
  "faults: drawing findings")
cp_json_assert_on("${out}" "faults: complete" complete)
file(READ "${base}/faults-review/sheets/sheet-01.html" page)
foreach(mark IN ITEMS D1 D15 E1)
  if(NOT page MATCHES ">${mark}</text>")
    cp_fail("faults: no mark ${mark}")
  endif()
endforeach()

# A net with one pin goes through a child sheet. KiCad lists its findings under
# the root sheet, and the review puts each one on the sheet that has the label.
file(COPY "${base}/plain/" DESTINATION "${base}/lonely")
cp_schem_read("${base}/lonely/bias.kicad_sch" text style)
string(REGEX REPLACE "(\\(label \")BIAS(\"[ \t\r\n]*\\(at 17\\.78 46\\.99)" "\\1OTHER\\2"
  changed "${text}")
if(changed STREQUAL text)
  cp_fail("lonely: the label did not change")
endif()
cp_schem_write("${base}/lonely/bias.kicad_sch" "${changed}" "${style}")
cp_schem_read("${base}/lonely/${name}.kicad_sch" text style)
string(REGEX REPLACE "(\\(label \")BIAS_A(\"[ \t\r\n]*\\(at 22\\.86 53\\.34)" "\\1OTHER_A\\2"
  changed "${text}")
if(changed STREQUAL text)
  cp_fail("lonely: the root label did not change")
endif()
cp_schem_write("${base}/lonely/${name}.kicad_sch" "${changed}" "${style}")
review(lonely 3)
string(JSON count LENGTH "${out}" electrical findings)
math(EXPR last "${count} - 1")
set(child 0)
foreach(index RANGE ${last})
  string(JSON rule GET "${out}" electrical findings ${index} rule)
  string(JSON page GET "${out}" electrical findings ${index} pages 0)
  string(JSON text GET "${out}" electrical findings ${index} items 0 text)
  if(rule STREQUAL "isolated_pin_label")
    message(STATUS "lonely: ${text} on page ${page}")
    if(text MATCHES "^Hierarchical Label|'(BIAS|OTHER)'$")
      cp_assert_eq("${page}" "2" "lonely: page of ${text}")
      math(EXPR child "${child} + 1")
    else()
      cp_assert_eq("${page}" "1" "lonely: page of ${text}")
    endif()
  endif()
endforeach()
if(child LESS 2)
  cp_fail("lonely: ${child} findings on the child sheet")
endif()

# The list of the open pins and the pin index have the name that a label gives.
string(JSON count LENGTH "${out}" electrical open_pins)
cp_assert_eq("${count}" "4" "lonely: open pins")
cp_json_assert_eq("${out}" "/BIAS_A" "lonely: name of an open net" electrical
  open_pins 1 net)
file(READ "${base}/lonely-review/index.html" page)
foreach(text IN ITEMS "<td>/BIAS_A</td>" "<td>OPEN /BIAS_A</td>")
  string(FIND "${page}" "${text}" at)
  if(at EQUAL -1)
    cp_fail("lonely: the page has no ${text}")
  endif()
endforeach()

# Two parts with one reference. The netlist is not a result then, and the review
# says so.
file(COPY "${base}/plain/" DESTINATION "${base}/repeated")
file(READ "${base}/repeated/bias.kicad_sch" text)
string(REGEX MATCHALL "\\(reference \"R[0-9]+\"\\)" references "${text}")
list(GET references 0 first)
list(REMOVE_DUPLICATES references)
list(GET references 1 second)
cp_schem_edit("${base}/repeated/bias.kicad_sch" "${second}" "${first}")
review(repeated 3)
if(NOT "repeated_reference" IN_LIST rules)
  cp_fail("repeated: findings ${rules}")
endif()
cp_json_assert_off("${out}" "repeated: complete" complete)
cp_json_assert_eq("${out}" "duplicate_reference" "repeated" electrical problem
  reason)

# A missing file. KiCad draws an empty sheet and gives no error.
file(COPY "${base}/plain/" DESTINATION "${base}/missing")
file(REMOVE "${base}/missing/bias.kicad_sch")
review(missing 3)
cp_assert_eq("${rules}" "broken_sheet_link;broken_sheet_link" "missing")
cp_json_assert_off("${out}" "missing: complete" complete)
cp_assert_absent("${base}/missing-review/drawings/sheet-02.svg" "missing")

check_installation()
message(STATUS "PASS installed_schematic_real_drawings")
