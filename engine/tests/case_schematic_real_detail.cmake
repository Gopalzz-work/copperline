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

check_installation()
message(STATUS "PASS installed_schematic_real_detail")
