# Ticket #12 with the pinned KiCad 10: the netlist and the electrical rule check
# of the real tool, and a re-save. The second case has the local symbols.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-kicad")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

# The reader of the engine and KiCad agree on contacts, crossings, junctions,
# names and reused sheets.
file(COPY "${FIXTURES}/schematic/contacts" DESTINATION "${base}")
file(READ "${base}/contacts/nets.txt" expected)
kicad_nets("${base}/contacts" contacts nets components)
cp_assert_eq("${nets}" "${expected}" "contacts: KiCad")
reader_nets("${base}/contacts" contacts nets)
cp_assert_eq("${nets}" "${expected}" "contacts: reader")
resave("${base}/contacts" contacts "${expected}" "${components}" contacts)

# Two stock parts, one of them with three units.
cp_schem_input("${base}/follower" dual-follower
  "resistor=part-evidence/records/resistor.json;amplifier=part-evidence/stock/lm358-soic8.json")
cp_schem_edit("${base}/follower/dual-follower.json" "CPA201DR" "LM358DR")
copperline("follower" 0 generate schematic "${base}/follower/plan.json"
  --output "${base}/follower-1")
cp_json_assert_eq("${out}" "available" "follower" drawings status)
cp_json_length("${out}" drawings drawings files)
cp_assert_eq("${drawings}" "4" "follower: one drawing for each unit")
file(GLOB drawings "${base}/follower-1/copperline-review/*.svg")
foreach(file IN LISTS drawings)
  file(READ "${file}" text)
  cp_assert_match("${text}" "<title>[^<]*unit[0-9]+.svg</title>"
    "follower: drawing without a time")
endforeach()
electrical_rules("${base}/follower-1" dual-follower)
kicad_nets("${base}/follower-1" dual-follower nets components)
cp_assert_eq("${nets}" "R201.1 R301.1 U1.8
R201.2 R202.1 U1.3
R202.2 R302.2 U1.4
R301.2 R302.1 U1.5
U1.1 U1.2
U1.6 U1.7
" "follower: nets of the input")
string(REGEX MATCHALL "<comp ref=\"U1\"" physical "${components}")
list(LENGTH physical count)
cp_assert_eq("${count}" "1" "follower: one physical part")
string(REGEX MATCHALL "Amplifier_Operational" stock "${components}")
if(stock STREQUAL "")
  cp_fail("follower: the stock library is not in the netlist")
endif()
resave("${base}/follower-1" dual-follower "${nets}" "${components}" follower)

intent_check("${base}/follower" "${base}/follower-1")

check_installation()
message(STATUS "PASS installed_schematic_real_kicad")
