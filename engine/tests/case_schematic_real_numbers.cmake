# Ticket #12 with the pinned KiCad 10: physical pin numbers such as A12 in a
# stock symbol and in a generated symbol. The circuit names them in
# copperline_pin_numbers records. Then stock symbols with stacked pins.
cmake_policy(SET CMP0054 NEW)
set(real_case "schematic-real-numbers")
include("${SCRIPTS}/schematic_real_helpers.cmake" NO_POLICY_SCOPE)

cp_schem_input("${base}/grid" grid-numbers
  "resistor=part-evidence/records/resistor.json;receptacle=part-evidence/stock/usb-c-receptacle.json;generated=part-evidence/stock/usb-c-receptacle.json")
set(record "${base}/grid/generated.json")
cp_schem_edit("${record}" "ZQC-16" "ZQC-16X")
cp_schem_edit("${record}" "\"CC1\"" "\"CCA\"")
cp_schem_edit("${record}" "\"SBU1\"" "\"AUX1\"")
cp_schem_edit("${record}" "\"USB_C_Receptacle_USB2.0_16P\"" "")
copperline("open symbols" 3 check part "${record}")
string(JSON count GET "${out}" open_symbols count)
string(JSON digest GET "${out}" open_symbols digest)
cp_schem_edit("${record}" "\"schema\":" "\"reviewed_rejection\": {\"reviewer\": \"R. Example\", \"date\": \"2026-12-22\", \"reason\": \"No open symbol has these functions\", \"symbol_count\": ${count}, \"digest\": \"${digest}\", \"named_symbols\": []}, \"schema\":")

copperline("grid" 0 generate schematic "${base}/grid/plan.json" --output
  "${base}/grid-1")
cp_json_assert_eq("${out}" "stock" "grid" parts 0 origin)
cp_json_assert_eq("${out}" "generated" "grid" parts 1 origin)
cp_json_assert_eq("${out}" "A8" "grid: textual number" no_connects 0 pin)
electrical_rules("${base}/grid-1" grid-numbers)
short_profile(Device power Connector Memory_EEPROM Reference_Voltage MCU_Texas
  Resistor_SMD Connector_USB Package_SO Package_SO_J-Lead Package_SON)
set(profile short)
kicad_nets("${base}/grid-1" grid-numbers nets components)
cp_assert_eq("${nets}" "J1.A1 J1.A12 J1.B1 J1.B12 J1.SH J2.A1 J2.A12 J2.B1 J2.B12 J2.SH R1.2 R2.2
J1.A4 J1.A9 J1.B4 J1.B9 J2.A4 J2.A9 J2.B4 J2.B9
J1.A5 R1.1
J1.A6 J1.B6 J2.A6 J2.B6
J1.A7 J1.B7 J2.A7 J2.B7
J1.A8
J1.B5 R2.1
J1.B8
J2.A5
J2.A8
J2.B5
J2.B8
" "grid: nets of the input")
file(READ "${base}/netlist.xml" text)
cp_assert_match("${text}" "name=\"/PORT/CC_A\"" "grid: a label names the pin A5")
resave("${base}/grid-1" grid-numbers "${nets}" "${components}" grid)
electrical_rules("${base}/grid-1" grid-numbers)

# Pins of installed symbols at one point: separate open pins (DS2431P), and one
# graphic pin for more than one pad (TL431PW, MSPM0C110xSDSG). KiCad gives each
# separate open pin its own net, and one net to the pads of one graphic pin.
cp_schem_input("${base}/stacked" stacked-pins
  "resistor=part-evidence/records/resistor.json;memory=part-evidence/stock/ds2431-tsoc6.json;reference=part-evidence/stock/tl431-tssop8.json;controller=part-evidence/stock/mspm0-wson8.json")
copperline("stacked" 0 generate schematic "${base}/stacked/plan.json" --output
  "${base}/stacked-1")
electrical_rules("${base}/stacked-1" stacked-pins)
kicad_nets("${base}/stacked-1" stacked-pins nets components)
cp_assert_eq("${nets}" "R1.1 R2.1 U3.4
R1.2 U2.1 U2.8
R2.2 U1.2 U3.5
U1.1 U2.6 U3.3 U3.9
U1.3
U1.4
U1.5
U1.6
U2.2 U2.3 U2.4 U2.5 U2.7
U3.1
U3.2
U3.6
U3.7
U3.8
" "stacked: nets of the input")
string(REPLACE "U1.3\nU1.4\nU1.5\nU1.6\n" "U1.3 U1.4 U1.5 U1.6\n" points
  "${nets}")
resave("${base}/stacked-1" stacked-pins "${nets}" "${components}" stacked
  "${points}")
electrical_rules("${base}/stacked-1" stacked-pins)
file(READ "${base}/stacked-1/stacked-pins.kicad_sch" text)
foreach(number IN ITEMS "[3,9]" "[2,3,4,5,7]")
  string(FIND "${text}" "(pin \"${number}\"" at)
  if(at EQUAL -1)
    cp_fail("stacked: no pin identity ${number} after a re-save")
  endif()
endforeach()

intent_check("${base}/grid" "${base}/grid-1")
intent_check("${base}/stacked" "${base}/stacked-1")

# Ticket #15: the review of these pins, with a pin index. Pins at one point have
# one place, and the number of a graphic pin gives each of its pads.
cp_schem_edit("${base}/stacked/plan.json" "\"project\": \"stacked-pins\","
  "\"project\": \"stacked-pins\", \"layouts\": [{\"sheet\": \"stacked-pins\", \"style\": \"detail\"}],")
copperline("stacked detail" 0 generate schematic "${base}/stacked/plan.json"
  --output "${base}/stacked-2")
kicad_nets("${base}/stacked-2" stacked-pins detail_nets components)
cp_assert_eq("${detail_nets}" "${nets}" "stacked detail: same nets")
file(COPY "${base}/stacked-2/" DESTINATION "${base}/stacked-3")
resave("${base}/stacked-3" stacked-pins "${nets}" "${components}"
  "stacked detail" "${points}")
foreach(name IN ITEMS grid-1 stacked-1 stacked-2 stacked-3)
  copperline("review ${name}" 0 generate review "${base}/${name}" --output
    "${base}/${name}-review")
  cp_json_assert_eq("${out}" "no_errors" "review ${name}" result)
  cp_json_assert_eq("${out}" "no_findings" "review ${name}: ${out}" drawing
    result)
  file(READ "${base}/${name}-review/drawings.json" text)
  if(text MATCHES "\"zone\": *null")
    cp_fail("review ${name}: a pin has no place")
  endif()
endforeach()

check_installation()
message(STATUS "PASS installed_schematic_real_numbers")
