# Ticket #14 with the pinned KiCad 10: a detail sheet with four equal input
# channels, functional groups and stock symbols. The style changes the drawing
# only, so the simple style gives the same circuit and the same identifiers of
# the symbols.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-detail")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)
short_profile(Amplifier_Operational Connector Connector_Generic Device power
  Package_SO Resistor_SMD Capacitor_SMD Connector_PinHeader_2.54mm TestPoint)
set(profile short)

cp_schem_input("${base}/stage" input-stage
  "resistor=part-evidence/stock/resistor.json;capacitor=schematic/capacitor.json;header=schematic/header.json;test-point=schematic/test-point.json;lm358-soic8=part-evidence/stock/lm358-soic8.json")
copperline("detail" 0 generate schematic "${base}/stage/plan.json" --output
  "${base}/detail")
electrical_rules("${base}/detail" input-stage)
kicad_nets("${base}/detail" input-stage nets components)
# The intent of the plan does not depend on the style.
intent_check("${base}/stage" "${base}/detail")
set(expected "C1.1 R1.2 R2.1 U1.3
C1.2 C2.2 C3.2 C4.2 C5.2 C6.2 C7.2 J1.8 R10.2 R2.2 R4.2 R6.2 R8.2 U1.4 U2.4
C2.1 R3.2 R4.1 U1.5
C3.1 R5.2 R6.1 U2.3
C4.1 R7.2 R8.1 U2.5
C5.1 J1.6 R10.1 R9.2
C6.1 C7.1 J1.7 R11.1 R9.1 U1.8 U2.8
J1.1 R1.1
J1.2 R3.1
J1.3 R5.1
J1.4 R7.1
J1.5
R11.2 TP4.1 U2.6 U2.7
TP1.1 U1.1 U1.2
TP2.1 U1.6 U1.7
TP3.1 U2.1 U2.2
")
cp_assert_eq("${nets}" "${expected}" "detail: nets of the input")

# The headings, and the state of the part that is not fitted.
file(READ "${base}/detail/inputs.kicad_sch" text)
foreach(heading IN ITEMS "Four input channels" "Signal paths" "Reference voltage"
    "Interface" "Supply pins and bypass")
  string(FIND "${text}" "(text \"${heading}\"" at)
  if(at EQUAL -1)
    cp_fail("detail: no heading ${heading}")
  endif()
endforeach()
# The pull resistor and the test points are on the wires of the channels.
foreach(heading IN ITEMS "Bias" "Test points")
  string(FIND "${text}" "(text \"${heading}\"" at)
  if(NOT at EQUAL -1)
    cp_fail("detail: a heading without a part: ${heading}")
  endif()
endforeach()
string(REGEX MATCHALL "\\(dnp yes\\)" absent "${text}")
list(LENGTH absent count)
cp_assert_eq("${count}" "1" "detail: parts that are not fitted")

# The identifiers of the symbols, without those of the drawing.
# Only a symbol has the fitted state before its identifier.
function(symbol_ids file out_ids)
  file(READ "${file}" body)
  string(REPLACE ";" "," body "${body}")
  string(REGEX MATCHALL "\\(dnp [a-z]*\\)\n\t\t\\(uuid \"[^\"]*\"\\)" symbols
    "${body}")
  string(REGEX MATCHALL "\\(uuid \"[^\"]*\"\\)" ids "${symbols}")
  list(SORT ids)
  set(${out_ids} "${ids}" PARENT_SCOPE)
endfunction()
cp_schem_edit("${base}/stage/plan.json" "\"detail\"" "\"simple\"")
copperline("simple" 0 generate schematic "${base}/stage/plan.json" --output
  "${base}/simple")
cp_json_assert_eq("${out}" "not_applicable" "simple: index" sheets 1 pin_index)
kicad_nets("${base}/simple" input-stage nets_simple components_simple)
cp_assert_eq("${nets_simple}" "${nets}" "simple: same nets")
# KiCad lists the identifiers of the units in the order of their positions.
string(REGEX REPLACE "<tstamps>[^<]*</tstamps>" "" fields "${components}")
string(REGEX REPLACE "<tstamps>[^<]*</tstamps>" "" fields_simple
  "${components_simple}")
cp_assert_eq("${fields_simple}" "${fields}" "simple: same components")
symbol_ids("${base}/detail/inputs.kicad_sch" ids)
symbol_ids("${base}/simple/inputs.kicad_sch" ids_simple)
list(LENGTH ids count)
cp_assert_eq("${count}" "28" "detail: identifiers of the symbols")
cp_assert_eq("${ids_simple}" "${ids}" "simple: same identifiers")

resave("${base}/detail" input-stage "${nets}" "${components}" detail)
electrical_rules("${base}/detail" input-stage)
file(READ "${base}/detail/inputs.kicad_sch" text)
string(FIND "${text}" "(text \"Reference voltage\"" at)
if(at EQUAL -1)
  cp_fail("detail: no heading after a re-save")
endif()

# A page that is too small stops the command. No text becomes smaller.
cp_schem_edit("${base}/stage/plan.json" "\"simple\"" "\"detail\", \"paper\": \"A4\"")
copperline("small page" 2 generate schematic "${base}/stage/plan.json" --output
  "${base}/small")
cp_json_assert_eq("${out}" "layout_page_full" "small page" error reason)
if(EXISTS "${base}/small")
  cp_fail("small page: a refused design has an output")
endif()

# Ticket #15: the pin index, the notes and the revision. The rows come from the
# texts of the file, and the nets come from KiCad.
function(index_agrees sheet nets count label)
  cp_run("${base}/cwd" rows err result "${INDEX_EXE}" --rows "${sheet}")
  cp_assert_eq("${result}" "0" "${label}: index (${err})")
  string(REGEX REPLACE "\n$" "" rows "${rows}")
  string(REPLACE "\n" ";" rows "${rows}")
  string(REGEX REPLACE "\n$" "" lines "${nets}")
  string(REPLACE "\n" ";" lines "${lines}")
  list(LENGTH rows found)
  cp_assert_eq("${found}" "${count}" "${label}: rows of the index")
  foreach(row IN LISTS rows)
    string(REGEX MATCH "^([^|]*)[|]([^|]*)[|]([^|]*)[|]([^|]*)$" all "${row}")
    set(pin "${CMAKE_MATCH_1}")
    set(net "${CMAKE_MATCH_3}")
    set(others "${CMAKE_MATCH_4}")
    set(own "")
    foreach(line IN LISTS lines)
      string(FIND " ${line} " " ${pin} " at)
      if(NOT at EQUAL -1)
        set(own "${line}")
      endif()
    endforeach()
    if(others STREQUAL "power")
      # The two supplies of the fixture have the pins of the amplifiers.
      cp_assert_match("${net}=${own}" "^(GND=.*U1.4 U2.4|V5=.*U1.8 U2.8)$"
        "${label}: supply at ${pin}")
      continue()
    endif()
    string(REGEX REPLACE " p[0-9]+" "" others "${others}")
    string(REPLACE " (not fitted)" "" others "${others}")
    string(REPLACE ", " ";" others "${others}")
    list(APPEND others "${pin}")
    list(REMOVE_ITEM others "")
    list(SORT others)
    list(JOIN others " " others)
    cp_assert_eq("${others}" "${own}" "${label}: ${row}")
  endforeach()
endfunction()

# The texts of a file in the order of its bytes.
function(sheet_texts file out_texts)
  file(READ "${file}" body)
  string(REPLACE ";" "," body "${body}")
  string(REPLACE "[" "(" body "${body}")
  string(REPLACE "]" ")" body "${body}")
  string(REGEX MATCHALL "\n\t\\(text \"[^\n]*" texts "${body}")
  list(SORT texts)
  set(${out_texts} "${texts}" PARENT_SCOPE)
endfunction()

cp_schem_edit("${base}/stage/plan.json" "\"detail\", \"paper\": \"A4\""
  "\"detail\"")
cp_schem_edit("${base}/stage/plan.json" "\"project\": \"input-stage\","
  "\"project\": \"input-stage\", \"revision\": \"B2\",")
cp_schem_edit("${base}/stage/plan.json" "\"sheet\": \"inputs\","
  "\"sheet\": \"inputs\", \"notes\": [{\"text\": \"The dividers give 2.5 V.\", \"source\": \"REQ-4\"}, {\"text\": \"R11 is a load for the test.\"}],")
copperline("review texts" 0 generate schematic "${base}/stage/plan.json"
  --output "${base}/texts")
cp_json_assert_eq("${out}" "B2" "revision" revision)
file(READ "${base}/texts/copperline-schematic.json" manifest)
foreach(document IN ITEMS "${out}" "${manifest}")
  cp_json_assert_eq("${document}" "on_sheet" "index" sheets 0 pin_index)
  cp_json_assert_eq("${document}" "on_sheet" "index" sheets 1 pin_index)
endforeach()
cp_json_assert_eq("${manifest}" "B2" "revision" revision)
kicad_nets("${base}/texts" input-stage nets_texts components_texts)
cp_assert_eq("${nets_texts}" "${nets}" "review texts: same nets")
index_agrees("${base}/texts/input-stage.kicad_sch" "${nets}" 8 "root index")
index_agrees("${base}/texts/inputs.kicad_sch" "${nets}" 16 "index")
sheet_texts("${base}/texts/inputs.kicad_sch" texts_before)
foreach(expected IN ITEMS "1. The dividers give 2.5 V. (REQ-4)"
    "2. R11 is a load for the test. (no source stated)" "Pins of U2" "Notes")
  string(FIND "${texts_before}" "(text \"${expected}\"" at)
  if(at EQUAL -1)
    cp_fail("review texts: no text ${expected}")
  endif()
endforeach()
resave("${base}/texts" input-stage "${nets}" "${components_texts}" "review texts")
sheet_texts("${base}/texts/inputs.kicad_sch" texts_after)
cp_assert_eq("${texts_after}" "${texts_before}" "review texts: re-save")
index_agrees("${base}/texts/inputs.kicad_sch" "${nets}" 16 "index of KiCad")
foreach(name IN ITEMS input-stage inputs)
  file(READ "${base}/texts/${name}.kicad_sch" text)
  cp_assert_match("${text}" "\\(rev \"B2\"\\)" "${name}: revision of KiCad")
endforeach()
electrical_rules("${base}/texts" input-stage)

# The review reads the tables of KiCad's own save and finds no fault.
copperline("review" 0 generate review "${base}/texts" --output
  "${base}/texts-review")
cp_json_assert_eq("${out}" "no_errors" "review: result" result)
cp_json_assert_eq("${out}" "no_findings" "review: ${out}" drawing result)
cp_json_assert_eq("${out}" "B2" "review: revision" sheets 1 revision)

# An edit of the circuit makes a line for a supply wrong. The supply comes from
# the root sheet, so KiCad has another name for it than the sheet. In the first
# project the pin gets the other supply, and in the second one it is open.
cp_schem_read("${base}/texts/inputs.kicad_sch" text style)
set(place "\\(at [0-9.]+ [0-9.]+ 90\\)")
foreach(variant IN ITEMS moved open)
  file(COPY "${base}/texts/" DESTINATION "${base}/${variant}")
  if(variant STREQUAL "moved")
    string(REGEX REPLACE "(\\(label )\"V5\"(\n\t\t${place})" "\\1\"GND\"\\2"
      edited "${text}")
  else()
    string(REGEX REPLACE "(\\(label \"V5\"\n\t\t)${place}"
      "\\1(at 12.7 12.7 90)" edited "${text}")
  endif()
  cp_schem_write("${base}/${variant}/inputs.kicad_sch" "${edited}" "${style}")
  copperline("${variant}" 3 generate review "${base}/${variant}" --output
    "${base}/${variant}-review")
  cp_assert_match("${out}" "\"other\":[ ]*\"U1.8 is on the net "
    "${variant}: index")
endforeach()

# A slash in the name of a net. The sheet has {slash} in the label and a slash in
# the index, and KiCad has a slash in the netlist.
file(COPY "${base}/stage/" DESTINATION "${base}/slash")
cp_schem_edit("${base}/slash/input-stage.json" "\"F1\"" "\"F/1\"")
copperline("slash" 0 generate schematic "${base}/slash/plan.json" --output
  "${base}/slashed")
file(READ "${base}/slashed/inputs.kicad_sch" text)
cp_assert_match("${text}" "label \"F{slash}1\"" "slash: label")
cp_assert_match("${text}" "F/1" "slash: index")
kicad_nets("${base}/slashed" input-stage nets_slash components_slash)
cp_assert_eq("${nets_slash}" "${nets}" "slash: same nets")
copperline("slash: review" 0 generate review "${base}/slashed" --output
  "${base}/slashed-review")
cp_json_assert_eq("${out}" "no_findings" "slash: ${out}" drawing result)
resave("${base}/slashed" input-stage "${nets}" "${components_slash}" "slash")
copperline("slash: review of KiCad" 0 generate review "${base}/slashed"
  --output "${base}/slashed-review-2")
cp_json_assert_eq("${out}" "no_findings" "slash: ${out}" drawing result)

check_installation()
message(STATUS "PASS installed_schematic_real_detail")
